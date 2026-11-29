#pragma once

#include "media.hpp"
#include "playback_controls.hpp"

#include <chrono>
#include <functional>

namespace si {

struct PlaybackClock {
  using TimePoint = std::chrono::steady_clock::time_point;

  std::function<TimePoint()> now;
  // The frame remains on screen throughout this wait and can be repainted.
  std::function<void(TimePoint, const DisplayFrame&)> wait_until;
  std::optional<std::chrono::milliseconds> maximum_frame_gap{};
};

using NextFrame = std::function<std::optional<DisplayFrame>()>;
using PresentFrame = std::function<void(const DisplayFrame&)>;

// Passing no clock streams every frame to a redirected sink. A terminal
// keeps the displayed frame, one pending presentation and one lookahead.
void play_once(DisplayFrame first, std::optional<DisplayFrame> second, AVRational frame_rate,
               const NextFrame& next_frame, const PresentFrame& present,
               const PlaybackClock* clock);

struct VideoPlayback {
  std::function<void()> check_interrupt;
  std::function<std::chrono::seconds()> take_skip;
  std::function<void(const DisplayFrame&, PlaybackProgress)> present;
  std::function<void(PlaybackProgress)> show_progress;
  std::function<void(PlaybackClock::TimePoint, const DisplayFrame&)> wait_until;
};

void play_video(MediaDecoder& decoder, DisplayFrame first, std::optional<DisplayFrame> second,
                const VideoPlayback& output);

}
