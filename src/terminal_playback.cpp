#include "terminal_playback.hpp"

#include "fit.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
#include <cerrno>
#include <cstdio>
#include <limits>
#include <span>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace si {
namespace {

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
using namespace std::chrono_literals;

constexpr auto enter_screen = "\033[?1049h\033[?25l";
constexpr auto leave_screen = "\033[?1049l\033[?25h";
constexpr auto cancel_picture = "\030\033\\";
constexpr auto home = "\033[1;1H";
constexpr auto clear_screen = "\033[2J";
constexpr std::size_t write_chunk = 4096;

int timeout_ms(TimePoint deadline) {
  const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
  return static_cast<int>(std::clamp(remaining.count(), decltype(remaining.count()){0},
      static_cast<decltype(remaining.count())>(std::numeric_limits<int>::max())));
}

#ifdef _WIN32

[[noreturn]] void windows_error(DWORD error, const char* operation) {
  throw std::system_error(static_cast<int>(error), std::system_category(), operation);
}

SRWLOCK control_lock = SRWLOCK_INIT;
HANDLE control_event = nullptr;
HANDLE writing_thread = nullptr;

BOOL signal_playback() {
  HANDLE signaled_event = nullptr;
  HANDLE writer = nullptr;
  AcquireSRWLockShared(&control_lock);
  if (control_event && SetEvent(control_event)) {
    signaled_event = control_event;
    writer = writing_thread;
  }
  ReleaseSRWLockShared(&control_lock);
  if (!signaled_event) return FALSE;

  if (writer) {
    detail::retry_console_cancellation([&] {
      AcquireSRWLockShared(&control_lock);
      // The writer can pass its event check before WriteFile has pending I/O.
      // Recheck registration under the lock so cleanup writes stay outside it.
      const bool retry = control_event == signaled_event && writing_thread == writer &&
          !CancelSynchronousIo(writer) && GetLastError() == ERROR_NOT_FOUND;
      ReleaseSRWLockShared(&control_lock);
      return retry;
    }, [] { Sleep(1); });
  }
  return TRUE;
}

BOOL WINAPI wake_on_control(DWORD event) {
  return (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) && signal_playback();
}

class TerminalDevice {
public:
  explicit TerminalDevice(bool seek_enabled) : seek_enabled_(seek_enabled) {
    const auto descriptor = _fileno(stdout);
    if (descriptor < 0) throw std::runtime_error("could not get console stdout");
    output_ = reinterpret_cast<HANDLE>(_get_osfhandle(descriptor));
    if (!GetConsoleMode(output_, &mode_)) windows_error(GetLastError(), "read console output mode");
    try {
      event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      if (!event_) windows_error(GetLastError(), "create playback interrupt event");
      seek_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
      if (!seek_event_) windows_error(GetLastError(), "create playback seek event");
      const auto process = GetCurrentProcess();
      if (!DuplicateHandle(process, GetCurrentThread(), process, &thread_, THREAD_TERMINATE,
                           FALSE, 0)) {
        windows_error(GetLastError(), "get playback thread handle");
      }
      AcquireSRWLockExclusive(&control_lock);
      control_event = event_;
      ReleaseSRWLockExclusive(&control_lock);
      if (!SetConsoleCtrlHandler(wake_on_control, TRUE)) {
        windows_error(GetLastError(), "install console interrupt handler");
      }
      handler_installed_ = true;
      if (!SetConsoleMode(output_, mode_ | ENABLE_PROCESSED_OUTPUT |
          ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        windows_error(GetLastError(), "enable virtual terminal output");
      }
      mode_changed_ = true;
      const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
      DWORD input_mode = 0;
      if (GetConsoleMode(input, &input_mode)) {
        keyboard_ = std::thread([this, input] { listen_for_keys(input); });
      }
    } catch (...) {
      restore();
      throw;
    }
  }

  ~TerminalDevice() { restore(); }

  void check_interrupt() const { check_wait(WaitForSingleObject(event_, 0)); }

  bool seek_pending() const { return keys_.pending(); }
  std::chrono::seconds take_skip() { return keys_.take(); }

  void wait_until(TimePoint until) const {
    const HANDLE handles[] = {event_, seek_event_};
    do {
      if (seek_pending()) return;
      const auto result = WaitForMultipleObjects(2, handles, FALSE, timeout_ms(until));
      check_wait(result);
      if (result == WAIT_OBJECT_0 + 1 && seek_pending()) return;
    } while (Clock::now() < until);
  }

  std::size_t write(std::span<const char> bytes, bool interruptible, TimePoint) const {
    if (interruptible) {
      set_writing_thread(thread_);
      try {
        check_interrupt();
      } catch (...) {
        set_writing_thread(nullptr);
        throw;
      }
    }
    DWORD written = 0;
    const auto size = static_cast<DWORD>(std::min(bytes.size(), write_chunk));
    const auto ok = WriteFile(output_, bytes.data(), size, &written, nullptr);
    const auto error = ok ? ERROR_SUCCESS : GetLastError();
    if (interruptible) {
      set_writing_thread(nullptr);
      check_interrupt();
    }
    if (!ok) windows_error(error, "write terminal output");
    return written;
  }

private:
  void listen_for_keys(HANDLE input) {
    // The same wakeup cancels a blocked WriteFile as well as a frame hold.
    const HANDLE handles[] = {event_, input};
    while (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
      INPUT_RECORD record{};
      DWORD count = 0;
      if (!ReadConsoleInputW(input, &record, 1, &count) || count == 0) return;
      if (record.EventType != KEY_EVENT || !record.Event.KeyEvent.bKeyDown) continue;
      const auto& key = record.Event.KeyEvent;
      if (key.wVirtualKeyCode == VK_ESCAPE || key.uChar.UnicodeChar == L'q') {
        quit_requested_.store(true);
        signal_playback();
        return;
      }
      if (seek_enabled_ && (key.wVirtualKeyCode == VK_LEFT || key.wVirtualKeyCode == VK_RIGHT)) {
        const auto direction = key.wVirtualKeyCode == VK_LEFT ? SeekDirection::backward : SeekDirection::forward;
        const auto now = Clock::now();
        for (WORD repeat = 0; repeat < key.wRepeatCount; ++repeat) keys_.press(direction, now);
        SetEvent(seek_event_);
      }
    }
  }

  void check_wait(DWORD result) const {
    if (result == WAIT_OBJECT_0) {
      if (quit_requested_.load()) throw PlaybackQuit{};
      throw PlaybackInterrupted{};
    }
    if (result == WAIT_FAILED) windows_error(GetLastError(), "wait for playback interrupt");
  }

  static void set_writing_thread(HANDLE thread) {
    AcquireSRWLockExclusive(&control_lock);
    writing_thread = thread;
    ReleaseSRWLockExclusive(&control_lock);
  }

  void restore() noexcept {
    if (keyboard_.joinable()) {
      SetEvent(event_);
      keyboard_.join();
    }
    if (mode_changed_) SetConsoleMode(output_, mode_);
    if (handler_installed_) SetConsoleCtrlHandler(wake_on_control, FALSE);
    AcquireSRWLockExclusive(&control_lock);
    writing_thread = nullptr;
    control_event = nullptr;
    ReleaseSRWLockExclusive(&control_lock);
    if (thread_) CloseHandle(thread_);
    if (seek_event_) CloseHandle(seek_event_);
    if (event_) CloseHandle(event_);
  }

  HANDLE output_ = INVALID_HANDLE_VALUE;
  HANDLE event_ = nullptr;
  HANDLE seek_event_ = nullptr;
  HANDLE thread_ = nullptr;
  std::thread keyboard_;
  std::atomic<bool> quit_requested_{false};
  bool seek_enabled_;
  SeekKeys keys_;
  DWORD mode_ = 0;
  bool handler_installed_ = false;
  bool mode_changed_ = false;
};

#else

[[noreturn]] void posix_error(const char* operation) {
  throw std::system_error(errno, std::generic_category(), operation);
}

// The local playback adapter owns the one SIGINT handler in this process.
// Track callbacks so a signal delivered to another thread cannot use a closed fd.
static_assert(std::atomic<int>::is_always_lock_free);
std::atomic<int> signal_fd{-1};
std::atomic<int> signal_callbacks{0};
std::atomic<int> interrupted{0};

void wake_on_signal(int) noexcept {
  const int error = errno;
  signal_callbacks.fetch_add(1);
  interrupted.store(1);
  const int fd = signal_fd.load();
  if (fd >= 0) {
    const char byte = 0;
    [[maybe_unused]] const auto ignored = ::write(fd, &byte, 1);
  }
  signal_callbacks.fetch_sub(1);
  errno = error;
}

class TerminalDevice {
public:
  explicit TerminalDevice(bool seek_enabled) : seek_enabled_(seek_enabled) {
    if (pipe(wake_.data()) == -1) posix_error("create playback interrupt pipe");
    try {
      for (const int fd : wake_) {
        if (fcntl(fd, F_SETFL, O_NONBLOCK) == -1 || fcntl(fd, F_SETFD, FD_CLOEXEC) == -1) {
          posix_error("configure playback interrupt pipe");
        }
      }
      previous_flags_ = fcntl(STDOUT_FILENO, F_GETFL);
      if (previous_flags_ == -1) posix_error("read terminal output flags");
      if (fcntl(STDOUT_FILENO, F_SETFL, previous_flags_ | O_NONBLOCK) == -1) {
        posix_error("configure terminal output");
      }
      flags_changed_ = true;
      struct sigaction action{};
      action.sa_handler = wake_on_signal;
      action.sa_flags = SA_RESTART;
      sigemptyset(&action.sa_mask);
      interrupted.store(0);
      signal_fd.store(wake_[1]);
      if (sigaction(SIGINT, &action, &previous_signal_) == -1) {
        posix_error("install playback interrupt handler");
      }
      handler_installed_ = true;
      if (tcgetpgrp(STDIN_FILENO) == getpgrp() && tcgetattr(STDIN_FILENO, &input_mode_) == 0) {
        auto keys = input_mode_;
        keys.c_lflag &= ~(ICANON | ECHO | ECHONL);
        keys.c_cc[VMIN] = 0;
        keys.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &keys) == -1) posix_error("enable playback keys");
        keyboard_ = STDIN_FILENO;
      }
    } catch (...) {
      restore();
      throw;
    }
  }

  ~TerminalDevice() { restore(); }

  void check_interrupt() {
    if (interrupted.load()) throw PlaybackInterrupted{};
    if (keyboard_ < 0) return;

    // A bare Esc and an arrow key begin with the same byte on a terminal.
    // Allow a short inter-byte delay (including over SSH) for CSI/SS3 keys.
    char bytes[64];
    const auto n = ::read(keyboard_, bytes, sizeof(bytes));
    if (n < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
      posix_error("read playback keys");
    }
    for (ssize_t i = 0; i < n; ++i) {
      const char key = bytes[i];
      if (key == '\033') {
        escape_ = Escape::prefix;
        escape_until_ = Clock::now() + 60ms;
      } else if (escape_ == Escape::prefix) {
        escape_ = (key == '[' || key == 'O') ? Escape::sequence : Escape::none;
      } else if (escape_ == Escape::sequence) {
        if (key >= '@' && key <= '~') {
          escape_ = Escape::none;
          if (seek_enabled_ && (key == 'C' || key == 'D')) {
            keys_.press(key == 'D' ? SeekDirection::backward : SeekDirection::forward, Clock::now());
          }
        }
      } else if (key == 'q') {
        throw PlaybackQuit{};
      }
    }
    if (escape_ == Escape::prefix && Clock::now() >= escape_until_) throw PlaybackQuit{};
  }

  void wait_until(TimePoint until) {
    wait_ready(false, true, until);
  }

  bool seek_pending() const { return keys_.pending(); }
  std::chrono::seconds take_skip() { return keys_.take(); }

  std::size_t write(std::span<const char> bytes, bool interruptible, TimePoint until) {
    const auto size = std::min(bytes.size(), write_chunk);
    while (true) {
      if (interruptible) check_interrupt();
      const auto written = ::write(STDOUT_FILENO, bytes.data(), size);
      if (written >= 0) return static_cast<std::size_t>(written);
      if (errno == EINTR) continue;
      if (errno != EAGAIN && errno != EWOULDBLOCK) posix_error("write terminal output");
      if ((!interruptible && Clock::now() >= until) || !wait_ready(true, interruptible, until)) {
        throw std::runtime_error("timed out restoring terminal output");
      }
    }
  }

private:
  bool wait_ready(bool output, bool interruptible, TimePoint until) {
    pollfd fds[] = {{output ? STDOUT_FILENO : -1, POLLOUT, 0},
                    {interruptible ? wake_[0] : -1, POLLIN, 0},
                    {interruptible ? keyboard_ : -1, POLLIN, 0}};
    while (true) {
      if (interruptible) check_interrupt();
      if (!output && seek_pending()) return true;
      const auto deadline = interruptible && escape_ == Escape::prefix ?
          std::min(until, escape_until_) : until;
      const int timeout = deadline == TimePoint::max() ? -1 : timeout_ms(deadline);
      const auto ready = poll(fds, 3, timeout);
      if (ready < 0) {
        if (errno == EINTR) continue;
        posix_error("wait for terminal output");
      }
      if (fds[2].revents & (POLLHUP | POLLERR | POLLNVAL)) fds[2].fd = -1;
      if (interruptible) check_interrupt();
      if (!output && seek_pending()) return true;
      if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
        throw std::runtime_error("terminal output is unavailable");
      }
      if (fds[0].revents & POLLOUT) return true;
      if (Clock::now() >= until) return false;
    }
  }

  void restore() noexcept {
    if (keyboard_ >= 0) tcsetattr(STDIN_FILENO, TCSANOW, &input_mode_);
    signal_fd.store(-1);
    if (handler_installed_) sigaction(SIGINT, &previous_signal_, nullptr);
    while (signal_callbacks.load()) std::this_thread::yield();
    if (flags_changed_) fcntl(STDOUT_FILENO, F_SETFL, previous_flags_);
    for (const int fd : wake_) close(fd);
  }

  enum class Escape { none, prefix, sequence };
  bool seek_enabled_;
  SeekKeys keys_;
  Escape escape_ = Escape::none;
  TimePoint escape_until_{};
  int keyboard_ = -1;
  termios input_mode_{};
  std::array<int, 2> wake_{};
  struct sigaction previous_signal_{};
  int previous_flags_ = 0;
  bool flags_changed_ = false;
  bool handler_installed_ = false;
};

#endif

bool same_size(Dimensions a, Dimensions b) {
  return a.width == b.width && a.height == b.height;
}

}

void SeekKeys::press(SeekDirection direction, TimePoint now) {
  const bool repeating = direction_ == direction && now - last_press_ <= 350ms;
  step_ = repeating ? std::min(step_ + 10, 60) : 10;
  direction_ = direction;
  last_press_ = now;
  const int skip = static_cast<int>(direction) * step_;
  auto queued = pending_.load();
  // Avoid queuing unbounded work if input outruns decoding.
  while (!pending_.compare_exchange_weak(queued, std::clamp(queued + skip, -3600, 3600))) {}
}

std::string format_playback_time(std::optional<std::chrono::microseconds> time) {
  if (!time) return "--:--:--";
  const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(*time).count();
  const auto pad = [](auto value) {
    return (value < 10 ? "0" : "") + std::to_string(value);
  };
  return pad(seconds / 3600) + ':' + pad(seconds / 60 % 60) + ':' + pad(seconds % 60);
}

std::string playback_status(PlaybackProgress progress, int columns) {
  if (columns <= 0) return {};
  auto text = format_playback_time(progress.position) + " / " + format_playback_time(progress.duration);
  if (text.size() >= static_cast<std::size_t>(columns)) {
    text.resize(columns);
    return text;
  }
  const int width = std::min(24, columns - static_cast<int>(text.size()) - 3);
  if (width > 0) {
    const auto fraction = progress.duration && *progress.duration > 0us ? std::clamp(
        static_cast<double>(progress.position.count()) / progress.duration->count(), 0.0, 1.0) : 0.0;
    const int filled = static_cast<int>(fraction * width);
    text += " [" + std::string(filled, '#') + std::string(width - filled, ' ') + ']';
  }
  return text;
}

int playback_status_row(const Viewport& view, int raster_height, int raster_row) {
  if (view.approximate) return view.cells.height - 1;
  const auto raster_rows = (static_cast<std::int64_t>(raster_height) * view.cells.height +
      view.pixels.height - 1) / view.pixels.height;
  return std::min(view.cells.height - 1, raster_row + static_cast<int>(raster_rows));
}

void hold_terminal_frame(TimePoint deadline, Dimensions bounds, const TerminalWait& wait,
                         const std::function<void(Dimensions)>& repaint) {
  constexpr auto interval = std::chrono::duration_cast<Clock::duration>(100ms);
  auto now = wait.now();
  while (now < deadline) {
    if (wait.seek_pending && wait.seek_pending()) return;
    const auto viewport = wait.measure();
    if (viewport && !same_size(viewport->usable_pixels, bounds) && wait.now() < deadline) {
      bounds = viewport->usable_pixels;
      repaint(bounds);
    }
    now = wait.now();
    if (now >= deadline) break;
    wait.wait_until(now + std::min(deadline - now, interval));
    now = wait.now();
  }
}

struct TerminalPlayback::State {
  State(Dimensions fallback, bool seek_enabled) : device(seek_enabled), cell_size(fallback) {}

  ~State() {
    try {
      restore_screen();
    } catch (...) {
      // Restore native modes on every exit, including an unavailable terminal.
    }
  }

  void control(std::string_view bytes, bool interruptible, TimePoint until = TimePoint::max()) {
    while (!bytes.empty()) {
      const auto count = device.write({bytes.data(), bytes.size()}, interruptible, until);
      if (!count) throw std::runtime_error("could not write terminal control sequence");
      bytes.remove_prefix(count);
    }
  }

  void restore_screen() {
    if (!entered) return;
    const auto until = Clock::now() + 1s;
    // If a write failed partway through a DCS, cancel it before sending CSI.
    if (writing_picture) control(cancel_picture, false, until);
    control(leave_screen, false, until);
    entered = false;
  }

  void draw(const DisplayFrame& frame, const Viewport& view) {
    device.check_interrupt();
    const auto new_bounds = view.usable_pixels;
    const auto picture = fit_frame(frame, new_bounds, pixels);
    const Dimensions size{static_cast<int>(picture.width), static_cast<int>(picture.height)};
    if (raster && (!same_size(*raster, size) || !same_size(bounds, new_bounds) ||
                   !same_size(viewport.cells, view.cells))) {
      control(clear_screen, true);
      status_text.clear();
    }
    control(home, true);
    writing_picture = true;
    encode_sixel(picture, {
      [&](std::span<const char> bytes) { return device.write(bytes, true, TimePoint::max()); },
      [] { return true; },
    });
    writing_picture = false;
    raster = size;
    bounds = new_bounds;
    viewport = view;
    draw_progress();
    device.check_interrupt();
  }

  void draw_progress() {
    if (!progress || !raster || viewport.cells.height < 2) return;
    auto text = playback_status(*progress, viewport.cells.width - 1);
    if (text == status_text) return;
    const auto row = playback_status_row(viewport, raster->height);
    control("\033[" + std::to_string(row + 1) + ";1H\033[2K" + text, true);
    status_text = std::move(text);
  }

  TerminalDevice device;
  Dimensions cell_size;
  Dimensions bounds;
  Viewport viewport{};
  std::optional<Dimensions> raster;
  std::optional<PlaybackProgress> progress;
  std::string status_text;
  std::vector<std::uint8_t> pixels;
  bool entered = false;
  bool writing_picture = false;
};

TerminalPlayback::TerminalPlayback(Dimensions cell_size, bool seek_enabled)
    : state_(std::make_unique<State>(cell_size, seek_enabled)) {
  state_->entered = true;
  state_->control(enter_screen, true);
}

TerminalPlayback::~TerminalPlayback() = default;

void TerminalPlayback::check_interrupt() const {
  state_->device.check_interrupt();
}

std::chrono::seconds TerminalPlayback::take_skip() {
  check_interrupt();
  return state_->device.take_skip();
}

void TerminalPlayback::present(const DisplayFrame& frame, std::optional<PlaybackProgress> progress) {
  check_interrupt();
  const auto viewport = measure_stdout(state_->cell_size);
  if (!viewport) throw std::runtime_error("terminal output is unavailable");
  state_->progress = progress;
  state_->draw(frame, *viewport);
}

void TerminalPlayback::show_progress(PlaybackProgress progress) {
  state_->progress = progress;
  state_->draw_progress();
}

void TerminalPlayback::hold_until(TimePoint deadline, const DisplayFrame& frame) {
  check_interrupt();
  std::optional<Viewport> viewport;
  const TerminalWait wait{
    Clock::now,
    [&](auto until) { state_->device.wait_until(until); },
    [&] { return viewport = measure_stdout(state_->cell_size); },
    [&] { return state_->device.seek_pending(); },
  };
  hold_terminal_frame(deadline, state_->bounds, wait,
      [&](Dimensions) { state_->draw(frame, *viewport); });
}

void TerminalPlayback::finish() {
  state_->restore_screen();
  check_interrupt();
}

}
