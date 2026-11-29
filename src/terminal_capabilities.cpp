#include "terminal.hpp"

#include <array>
#include <charconv>
#include <chrono>
#include <optional>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace si {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr auto timeout = 800ms;
constexpr std::string_view primary_da = "\033[c";
enum class Result { supported, unsupported, unknown, redirected };

// Collect one CSI ? model ; feature ... c response across reads. Ignore
// unrelated input and restart at a new CSI after an incomplete response.
class DeviceAttributes {
public:
  std::optional<Result> feed(unsigned char byte) {
    if (byte == 0x1b) {
      state_ = State::escape;
    } else if (byte == 0x9b || (state_ == State::escape && byte == '[')) {
      state_ = State::csi;
    } else if (state_ == State::csi && byte == '?') {
      state_ = State::parameters;
      size_ = 0;
    } else if (state_ == State::parameters && byte == 'c') {
      state_ = State::idle;
      return parse();
    } else if (state_ == State::parameters && size_ < parameters_.size() &&
               ((byte >= '0' && byte <= '9') || byte == ';')) {
      parameters_[size_++] = static_cast<char>(byte);
    } else {
      state_ = State::idle;
    }
    return std::nullopt;
  }

private:
  std::optional<Result> parse() const {
    auto field = parameters_.data();
    const auto end = field + size_;
    int model = -1;
    bool sixel = false;
    for (;;) {
      int number = 0;
      const auto [next, error] = std::from_chars(field, end, number);
      if (error != std::errc{}) return std::nullopt;
      if (model < 0) model = number;
      // VT100 uses an option bitmask. Later DA1 replies list feature numbers.
      else if (model != 1 && number == 4) sixel = true;
      if (next == end) return sixel ? Result::supported : Result::unsupported;
      if (*next != ';') return std::nullopt;
      field = next + 1;
    }
  }

  enum class State { idle, escape, csi, parameters };
  State state_ = State::idle;
  std::array<char, 256> parameters_{};
  std::size_t size_ = 0;
};

int remaining_ms(Clock::time_point deadline) {
  return static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()).count());
}

#ifdef _WIN32
Result query_console(HANDLE output, HANDLE input) {
  DWORD written = 0;
  if (!WriteFile(output, primary_da.data(), static_cast<DWORD>(primary_da.size()), &written, nullptr) ||
      written != primary_da.size()) return Result::unknown;
  DeviceAttributes reply;
  const auto deadline = Clock::now() + timeout;
  for (int ms; (ms = remaining_ms(deadline)) > 0;) {
    if (WaitForSingleObject(input, ms) != WAIT_OBJECT_0) break;
    INPUT_RECORD record{};
    DWORD count = 0;
    if (!ReadConsoleInputW(input, &record, 1, &count) || !count) break;
    if (record.EventType != KEY_EVENT) continue;
    const auto& key = record.Event.KeyEvent;
    if (key.bKeyDown && key.uChar.UnicodeChar <= 0xff) {
      if (const auto result = reply.feed(static_cast<unsigned char>(key.uChar.UnicodeChar))) return *result;
    }
  }
  return Result::unknown;
}

Result probe_stdout() {
  const auto output = GetStdHandle(STD_OUTPUT_HANDLE);
  DWORD output_mode = 0;
  if (!GetConsoleMode(output, &output_mode)) return Result::redirected;
  const auto input = CreateFileW(L"CONIN$", GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (input == INVALID_HANDLE_VALUE) return Result::unknown;
  Result result = Result::unknown;
  // Windows queues replies as console input records regardless of the input mode.
  if (SetConsoleMode(output, output_mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
    result = query_console(output, input);
    SetConsoleMode(output, output_mode);
  }
  CloseHandle(input);
  return result;
}
#else
Result query_tty(int fd) {
  if (fd >= FD_SETSIZE) return Result::unknown;
  if (write(fd, primary_da.data(), primary_da.size()) != static_cast<ssize_t>(primary_da.size())) return Result::unknown;
  DeviceAttributes reply;
  const auto deadline = Clock::now() + timeout;
  for (int ms; (ms = remaining_ms(deadline)) > 0;) {
    // macOS poll() reports /dev/tty as invalid. select() can wait on it
    // when the gallery needs the controlling terminal with redirected output.
    fd_set input;
    FD_ZERO(&input);
    FD_SET(fd, &input);
    timeval wait{ms / 1000, (ms % 1000) * 1000};
    const int ready = select(fd + 1, &input, nullptr, nullptr, &wait);
    if (ready < 0 && errno == EINTR) continue;
    if (ready <= 0) break;
    unsigned char byte;
    const auto count = read(fd, &byte, 1);
    if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (count != 1) break;
    if (auto result = reply.feed(byte)) return *result;
  }
  return Result::unknown;
}

Result probe_tty(int fd) {
  termios saved{};
  Result result = Result::unknown;
  const auto foreground = tcgetpgrp(fd);
  if ((foreground < 0 || foreground == getpgrp()) && tcgetattr(fd, &saved) == 0) {
    // Restore the shell's modes before honoring an interrupt or job suspension.
    sigset_t blocked, previous;
    sigemptyset(&blocked);
    for (int signal : {SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGTSTP, SIGTTIN, SIGTTOU})
      sigaddset(&blocked, signal);
    if (sigprocmask(SIG_BLOCK, &blocked, &previous) == 0) {
      auto raw = saved;
      raw.c_lflag &= ~(ICANON | ECHO | ECHONL);
      raw.c_cc[VMIN] = 1;
      raw.c_cc[VTIME] = 0;
      if (tcsetattr(fd, TCSANOW, &raw) == 0) {
        result = query_tty(fd);
        while (tcsetattr(fd, TCSANOW, &saved) < 0 && errno == EINTR) {}
      }
      sigprocmask(SIG_SETMASK, &previous, nullptr);
    }
  }
  return result;
}

Result probe_stdout() {
  if (!isatty(STDOUT_FILENO)) return Result::redirected;
  // Use stdout's terminal even when stdin is a file or pipe.
  const char* path = ttyname(STDOUT_FILENO);
  const int fd = path ? open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC) : -1;
  if (fd < 0) return Result::unknown;
  const auto result = probe_tty(fd);
  close(fd);
  return result;
}
#endif

void require_sixel(Result result) {
  switch (result) {
    case Result::unsupported:
      throw std::runtime_error("this terminal does not advertise SIXEL support. Use a SIXEL-capable terminal or pass --force-sixel if graphics are enabled.");
    case Result::unknown:
      throw std::runtime_error("could not confirm SIXEL support. If this terminal supports SIXEL, pass --force-sixel.");
    default:
      return;
  }
}
}

void check_sixel_output() { require_sixel(probe_stdout()); }

#ifndef _WIN32
void check_sixel_terminal(int tty) { require_sixel(probe_tty(tty)); }
#endif
}
