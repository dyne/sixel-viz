#include "playback.hpp"

#include <algorithm>
#include <limits>
#include <utility>

extern "C" {
#include <libavutil/mathematics.h>
}

namespace si {
namespace {

using TimePoint = PlaybackClock::TimePoint;
using Clock = std::chrono::steady_clock;
using Microseconds = std::chrono::microseconds;
using namespace std::chrono_literals;

constexpr AVRational microsecond_base{1, 1'000'000};
// Leave headroom for converting relative offsets back to the native clock.
constexpr auto maximum_offset = std::chrono::duration_cast<Microseconds>(
    TimePoint::duration::max() / 2);

bool positive(AVRational ratio) {
  return ratio.num > 0 && ratio.den > 0;
}

std::optional<Microseconds> media_time(std::int64_t ticks, AVRational time_base) {
  if (ticks <= 0 || !positive(time_base)) return std::nullopt;
  const Microseconds scaled{av_rescale_q(ticks, time_base, microsecond_base)};
  if (scaled <= 0us || scaled > maximum_offset) return std::nullopt;
  return scaled;
}

std::optional<Microseconds> timestamp_offset(std::int64_t pts, std::int64_t start, AVRational base) {
  if (pts < start) return std::nullopt;
  if (pts == start) return 0us;
  // Subtract without signed overflow even if the input starts at a negative PTS.
  const auto ticks = static_cast<std::uint64_t>(pts) - static_cast<std::uint64_t>(start);
  if (ticks > std::numeric_limits<std::int64_t>::max()) return std::nullopt;
  return media_time(static_cast<std::int64_t>(ticks), base);
}

Microseconds fallback_interval(AVRational rate) {
  if (!positive(rate)) return 40ms;
  const Microseconds interval{av_rescale_q(1, {rate.den, rate.num}, microsecond_base)};
  return std::clamp(interval, Microseconds{1ms}, Microseconds{1s});
}

TimePoint deadline(TimePoint origin, Microseconds offset) {
  const auto delta = std::chrono::duration_cast<TimePoint::duration>(offset);
  return origin > TimePoint::max() - delta ? TimePoint::max() : origin + delta;
}

class Timeline {
public:
  Timeline(const DisplayFrame& first, AVRational rate) : fallback_(fallback_interval(rate)) {
    set_anchor(first);
  }

  Microseconds advance(const DisplayFrame& frame) {
    const auto timestamp = offset_from_anchor(frame);
    if (timestamp && *timestamp > offset_) {
      offset_ = *timestamp;
    } else {
      offset_ += std::min(fallback_, maximum_offset - offset_);
    }
    if (!anchor_pts_) set_anchor(frame);
    return offset_;
  }

  Microseconds final_duration(const DisplayFrame& frame) const {
    return media_time(frame.duration.value_or(0), frame.time_base).value_or(fallback_);
  }

private:
  void set_anchor(const DisplayFrame& frame) {
    if (frame.pts && positive(frame.time_base)) {
      anchor_pts_ = frame.pts;
      anchor_base_ = frame.time_base;
      anchor_offset_ = offset_;
    }
  }

  std::optional<Microseconds> offset_from_anchor(const DisplayFrame& frame) const {
    if (!anchor_pts_ || !frame.pts ||
        frame.time_base.num != anchor_base_.num || frame.time_base.den != anchor_base_.den) {
      return std::nullopt;
    }
    const auto elapsed = timestamp_offset(*frame.pts, *anchor_pts_, frame.time_base);
    if (!elapsed || *elapsed > maximum_offset - anchor_offset_) return std::nullopt;
    return anchor_offset_ + *elapsed;
  }

  Microseconds fallback_;
  Microseconds offset_{};
  std::optional<std::int64_t> anchor_pts_;
  AVRational anchor_base_{0, 1};
  Microseconds anchor_offset_{};
};

void hold_until(const PlaybackClock& clock, TimePoint until, const DisplayFrame& held) {
  if (clock.now() < until) clock.wait_until(until, held);
}

}

void play_once(DisplayFrame held, std::optional<DisplayFrame> pending, AVRational frame_rate,
               const NextFrame& next_frame, const PresentFrame& present,
               const PlaybackClock* clock) {
  if (!clock) {
    present(held);
    if (!pending) pending = next_frame();
    if (!pending) return;
    present(*pending);
    while (const auto next = next_frame()) present(*next);
    return;
  }

  Timeline timeline{held, frame_rate};
  const auto origin = clock->now();
  present(held);
  auto last_presented = clock->maximum_frame_gap ? clock->now() : origin;
  if (!pending) pending = next_frame();
  if (!pending) {
    hold_until(*clock, deadline(clock->now(), timeline.final_duration(held)), held);
    return;
  }
  auto offset = timeline.advance(*pending);
  while (true) {
    auto next = next_frame();
    const auto starts = deadline(origin, offset);
    if (!next) {
      hold_until(*clock, starts, held);
      present(*pending);
      // With no successor, hold the fully written picture for its display interval.
      const auto ends = deadline(clock->now(), timeline.final_duration(*pending));
      hold_until(*clock, ends, *pending);
      return;
    }

    offset = timeline.advance(*next);
    hold_until(*clock, starts, held);
    const auto now = clock->now();
    if (now < deadline(origin, offset) ||
        (clock->maximum_frame_gap && now - last_presented >= *clock->maximum_frame_gap)) {
      present(*pending);
      held = std::move(*pending);
      if (clock->maximum_frame_gap) last_presented = clock->now();
    }
    pending = std::move(*next);
  }
}

void play_video(MediaDecoder& decoder, DisplayFrame first, std::optional<DisplayFrame> second,
                const VideoPlayback& output) {
  struct SeekLanded {
    DisplayFrame frame;
    Microseconds position;
  };
  const auto first_pts = first.pts;
  const auto time_base = first.time_base;
  auto duration = decoder.duration();
  if (duration && *duration > maximum_offset) duration.reset();
  const auto limit = duration.value_or(maximum_offset);
  const auto rate = decoder.frame_rate();
  Microseconds start_position{};
  for (;;) {
    const auto start = Clock::now();
    auto visible_position = start_position;
    const auto progress = [&] {
      const auto elapsed = std::chrono::duration_cast<Microseconds>(Clock::now() - start);
      return PlaybackProgress{start_position + std::min(elapsed, limit - start_position), duration};
    };
    const auto seek_if_requested = [&] {
      const auto skip = output.take_skip();
      if (skip == 0s || !first_pts) return;
      const auto end = duration ? *duration - 1us : limit;
      const auto current = std::min(visible_position, end);
      const auto target = std::clamp(current + skip, 0us, end);
      if (target == current) return;
      if (auto frame = decoder.seek(*first_pts, target, output.check_interrupt)) {
        const auto actual = frame->pts ? timestamp_offset(*frame->pts, *first_pts, time_base) : std::nullopt;
        throw SeekLanded{std::move(*frame), std::min(actual.value_or(target), limit)};
      }
    };
    const PlaybackClock clock{Clock::now, [&](TimePoint until, const DisplayFrame& frame) {
      do {
        seek_if_requested();
        const auto status = progress();
        visible_position = status.position;
        output.show_progress(status);
        output.wait_until(std::min(until, Clock::now() + 100ms), frame);
      } while (Clock::now() < until);
      seek_if_requested();
    }, 125ms};
    try {
      play_once(std::move(first), std::move(second), rate,
          [&] {
            output.check_interrupt();
            seek_if_requested();
            return decoder.next_frame();
          },
          [&](const DisplayFrame& frame) {
            auto status = progress();
            if (first_pts && frame.pts) {
              // If rendering or decoding falls behind, report the frame actually
              // on screen so the time and next seek do not run ahead of it.
              if (const auto position = timestamp_offset(*frame.pts, *first_pts, time_base)) {
                status.position = std::min(*position, limit);
              }
            }
            visible_position = status.position;
            output.present(frame, status);
          }, &clock);
      return;
    } catch (SeekLanded& landed) {
      start_position = landed.position;
      first = std::move(landed.frame);
      second.reset();
    }
  }
}

}
