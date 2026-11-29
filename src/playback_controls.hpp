#pragma once

#include "terminal.hpp"

#include <atomic>
#include <chrono>
#include <optional>
#include <string>

namespace si {

struct PlaybackProgress {
  std::chrono::microseconds position;
  std::optional<std::chrono::microseconds> duration;
};

enum class SeekDirection { backward = -1, forward = 1 };

class SeekKeys {
public:
  // One input owner records repeats. Playback can drain them from another
  // thread, as it does with native Windows console input.
  void press(SeekDirection direction, std::chrono::steady_clock::time_point now);
  bool pending() const { return pending_.load() != 0; }
  std::chrono::seconds take() { return std::chrono::seconds{pending_.exchange(0)}; }

private:
  std::optional<SeekDirection> direction_;
  std::chrono::steady_clock::time_point last_press_;
  int step_ = 0;
  std::atomic<int> pending_{0};
};

std::string format_playback_time(std::optional<std::chrono::microseconds> time);
std::string playback_status(PlaybackProgress progress, int columns);
// Return the zero-based cell row just below the raster.
int playback_status_row(const Viewport& view, int raster_height, int raster_row = 0);

}
