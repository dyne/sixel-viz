#pragma once

#include "playback_controls.hpp"

#include <chrono>
#include <functional>
#include <memory>

namespace si {

struct DisplayFrame;

struct PlaybackInterrupted {};
struct PlaybackQuit {};

namespace detail {

// Retry a registered console write while synchronous I/O is not yet pending.
template<class TryCancel, class Pause>
void retry_console_cancellation(TryCancel try_cancel, Pause pause) {
  while (try_cancel()) pause();
}

}

struct TerminalWait {
  using TimePoint = std::chrono::steady_clock::time_point;

  std::function<TimePoint()> now;
  std::function<void(TimePoint)> wait_until;
  std::function<std::optional<Viewport>()> measure;
  std::function<bool()> seek_pending{};
};

void hold_terminal_frame(TerminalWait::TimePoint deadline, Dimensions bounds,
                         const TerminalWait& wait,
                         const std::function<void(Dimensions)>& repaint);

class TerminalPlayback {
public:
  explicit TerminalPlayback(Dimensions cell_size, bool seek_enabled = false);
  ~TerminalPlayback();

  void check_interrupt() const;
  std::chrono::seconds take_skip();
  void present(const DisplayFrame& frame, std::optional<PlaybackProgress> progress = {});
  void show_progress(PlaybackProgress progress);
  void hold_until(TerminalWait::TimePoint deadline, const DisplayFrame& frame);
  void finish();

private:
  struct State;
  std::unique_ptr<State> state_;
};

}
