#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr auto shell_before = "SHELL-BEFORE";
constexpr auto shell_after = "SHELL-AFTER=";
constexpr auto start_screen = "\033[?1049h\033[?25l";
constexpr auto end_screen = "\033[?1049l\033[?25h";
constexpr auto home = "\033[1;1H";
constexpr auto erase = "\033[2J";
constexpr auto dcs = "\033P";
constexpr auto st = "\033\\";
constexpr auto cancel = "\030\033\\";

void require(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

class PtyProcess {
public:
  PtyProcess(const char* self, const char* program, const char* input, winsize initial, bool force) {
    child_ = forkpty(&master_, nullptr, nullptr, &initial);
    require(child_ >= 0, "could not start a process on a pseudoterminal");
    if (child_ == 0) {
      termios settings{};
      if (tcgetattr(STDIN_FILENO, &settings) < 0) _exit(90);
      settings.c_lflag = (settings.c_lflag | ISIG | NOFLSH) & ~ECHO;
      settings.c_cc[VINTR] = 3;
      if (tcsetattr(STDIN_FILENO, TCSANOW, &settings) < 0) _exit(91);
      execl("/bin/sh", "sh", "-c",
            "saved=$(\"$3\" --input-mode) || exit 93; trap ':' INT; printf 'SHELL-BEFORE\\n'; \"$1\" \"$4\" \"$2\"; "
            "status=$?; test \"$saved\" = \"$(\"$3\" --input-mode)\" || status=94; printf 'SHELL-AFTER=%s\\n' \"$status\"; exit \"$status\"",
            "sh", program, input, self, force ? "--force-sixel" : "--", static_cast<char*>(nullptr));
      _exit(92);
    }
  }

  ~PtyProcess() {
    if (child_ > 0) {
      kill(-child_, SIGKILL);
      kill(child_, SIGKILL);
      while (waitpid(child_, nullptr, 0) < 0 && errno == EINTR) {}
    }
    close(master_);
  }

  std::size_t read_through(std::string_view marker, std::size_t start,
                           std::chrono::milliseconds budget) {
    const auto deadline = Clock::now() + budget;
    while (true) {
      if (const auto found = captured.find(marker, start); found != std::string::npos) return found;
      const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
      require(remaining.count() > 0, "timed out waiting for terminal bytes");
      pollfd input{master_, POLLIN, 0};
      const int result = poll(&input, 1, static_cast<int>(remaining.count()));
      if (result < 0 && errno == EINTR) continue;
      require(result > 0 && (input.revents & POLLIN), "terminal closed or stopped producing output");
      char data[4096];
      const auto count = read(master_, data, sizeof(data));
      if (count < 0 && errno == EINTR) continue;
      require(count > 0, "could not read captured terminal bytes");
      captured.append(data, static_cast<std::size_t>(count));
    }
  }

  void reply_to_probe(std::string_view response) {
    read_through("\033[c", 0, 2500ms);
    require(captured.find(dcs) == std::string::npos, "picture started before capability reply");
    if (!response.empty()) type(response);
  }

  void resize(winsize size) {
    require(ioctl(master_, TIOCSWINSZ, &size) == 0, "could not resize pseudoterminal");
  }

  void type(std::string_view keys) {
    require(write(master_, keys.data(), keys.size()) == static_cast<ssize_t>(keys.size()),
            "could not send playback keys");
  }

  void expect_return(int code, std::chrono::milliseconds budget, bool playback = true,
                     std::string_view diagnostic = {}) {
    const auto prompt = read_through(shell_after, 0, budget);
    read_through("\n", prompt, budget);
    if (captured.compare(prompt, std::string{shell_after}.size() + 2, std::string{shell_after} + "94") == 0)
      throw std::runtime_error("playback changed the shell input settings");
    const auto entered = captured.find(start_screen);
    const auto left = captured.find(end_screen);
    if (playback) {
      require(captured.find(shell_before) < entered && entered < left && left < prompt,
              "shell text must surround one alternate-screen session");
      require(captured.find(start_screen, entered + 1) == std::string::npos &&
              captured.find(end_screen, left + 1) == std::string::npos,
              "alternate screen entered or left more than once");
    } else {
      require(captured.find(shell_before) < prompt && entered == std::string::npos &&
              left == std::string::npos, "gallery needs to stay on the primary screen");
    }
    if (diagnostic.empty()) {
      require(captured.find("si: ") == std::string::npos, "CLI emitted an error diagnostic");
    } else {
      require(captured.find(diagnostic) != std::string::npos, "missing capability diagnostic");
      require(captured.find(dcs) == std::string::npos, "image data sent after failed probe");
    }
    int status = 0;
    pid_t exited;
    do {
      exited = waitpid(child_, &status, 0);
    } while (exited < 0 && errno == EINTR);
    require(exited == child_, "could not read shell exit status");
    child_ = -1;
    require(WIFEXITED(status) && WEXITSTATUS(status) == code, "unexpected shell exit status");
  }

  std::string captured;

private:
  int master_ = -1;
  pid_t child_ = -1;
};

int parameter(std::string_view& bytes) {
  int value = 0;
  const auto [end, err] = std::from_chars(bytes.data(), bytes.data() + bytes.size(), value);
  require(err == std::errc{}, "malformed SIXEL raster parameters");
  bytes.remove_prefix(end - bytes.data());
  return value;
}

std::size_t expect_picture(PtyProcess& process, std::size_t offset, int width, int height,
                           bool cleared, std::chrono::milliseconds budget) {
  const auto start = process.read_through(dcs, offset, budget);
  const auto end = process.read_through(st, start + 2, budget);
  const auto prefix = std::string_view{process.captured}.substr(offset, start - offset);
  require(prefix.ends_with(home), "SIXEL picture did not start at terminal origin");
  require((prefix.find(erase) != std::string_view::npos) == cleared,
          "stale raster clearing did not match the size change");
  auto picture = std::string_view{process.captured}.substr(start, end - start);
  const auto raster = picture.find('"');
  require(raster != std::string_view::npos, "missing SIXEL raster attributes");
  picture.remove_prefix(raster + 1);
  for (int part = 0; part < 2; ++part) {
    require(parameter(picture) > 0 && picture.starts_with(';'), "invalid SIXEL pixel aspect");
    picture.remove_prefix(1);
  }
  require(parameter(picture) == width && picture.starts_with(';'), "unexpected SIXEL width");
  picture.remove_prefix(1);
  require(parameter(picture) == height, "unexpected SIXEL height");
  return end + 2;
}

void check_resize(PtyProcess& process) {
  auto next = expect_picture(process, 0, 480, 300, false, 2500ms);
  process.resize({20, 34, 272, 320});
  next = expect_picture(process, next, 272, 170, true, 900ms);
  process.resize({25, 50, 400, 400});
  next = expect_picture(process, next, 400, 250, true, 900ms);
  next = expect_picture(process, next, 400, 250, false, 5000ms);
  next = expect_picture(process, next, 400, 250, false, 1500ms);
  process.expect_return(0, 1500ms);
  const auto left = process.captured.find(end_screen);
  const auto still = process.captured.find(dcs, next);
  require(left < still && still < process.captured.find(shell_after), "expected a still after playback");
  const auto end = process.captured.find(st, still);
  require(end != std::string::npos, "expected a complete still after playback");
  const auto caption = std::string_view{process.captured}.substr(end + 2);
  require(caption.starts_with("\0338") && caption.substr(0, caption.find('\r')).ends_with("resize-motion.gif") &&
          process.captured.find(dcs, still + 2) == std::string::npos,
          "expected one final still and caption on the primary screen");
  std::cout << "PTY frames 480x300, 272x170, 400x250, 400x250, 400x250; shell returned 0\n";
}

void check_gallery(PtyProcess& process) {
  process.expect_return(0, 2500ms, false);
  const auto start = process.captured.find(dcs);
  const auto end = process.captured.find(st, start);
  require(start < end && end != std::string::npos, "missing first SIXEL preview");
  const auto right = process.captured.find(dcs, end + 2);
  const auto right_end = process.captured.find(st, right);
  require(right < right_end && right_end != std::string::npos, "missing second SIXEL preview");
  const auto third = process.captured.find(dcs, right_end + 2);
  const auto third_end = process.captured.find(st, third);
  require(third < third_end && third_end != std::string::npos, "missing third SIXEL preview");
  const auto bytes = std::string_view{process.captured};
  const auto after_left = bytes.substr(end + 2, right - end - 2);
  require(after_left.starts_with("\0338\033[2A") &&
          after_left.find("catalog/left.png") != std::string_view::npos &&
          after_left.ends_with("\033[29A\033[41G"),
          "expected the left caption below its preview and the tall preview on the right");
  const auto after_right = bytes.substr(right_end + 2, third - right_end - 2);
  // The portrait spans 27 raster rows, the PNG one. Their tile ends are
  // 26 rows apart, so the third preview can start immediately on the left.
  require(after_right.starts_with("\0338\033[2A\033[41G") &&
          after_right.find("catalog/right.svg") != std::string_view::npos &&
          after_right.ends_with("\0338\r\0337\033[26A"),
          "expected the next preview in the shorter column without scrolling");
  const auto after_third = bytes.substr(third_end + 2);
  require(after_third.starts_with("\0338\033[25A") &&
          after_third.find("catalog/third.gif") < after_third.find(shell_after),
          "expected the third caption below its preview and the prompt below the gallery");
  std::cout << "PTY gallery tiles flow independently with captions below each preview\n";
}

void check_gallery_width(PtyProcess& process, bool wide) {
  process.expect_return(0, 2500ms, false);
  const auto& output = process.captured;
  std::size_t pos = 0;
  for (int index = 0; index < 3; ++index) {
    const auto start = output.find(dcs, pos);
    const auto end = output.find(st, start);
    require(start < end && end != output.npos, "missing preview at this terminal width");
    const auto placement = std::string_view{output}.substr(pos, start - pos);
    if (wide && index > 0) {
      require(placement.ends_with(index == 1 ? "\033[41G" : "\033[81G"),
              "previews should occupy three distinct columns at 120 cells");
    } else {
      require(placement.find('G') == placement.npos, "expected preview at the left margin");
    }
    pos = end + 2;
  }
  require(output.find(dcs, pos) == output.npos, "unexpected extra preview");
}

void check_video_caption(PtyProcess& process, bool estimated) {
  process.expect_return(0, 2500ms, false);
  const std::string_view output = process.captured;
  const auto raster = output.find(dcs);
  const auto raster_end = output.find(st, raster);
  const auto caption = output.find("catalog-video/clip.mkv");
  const auto details = output.find("size 8 x 4 - length 00:01:40");
  require(raster < raster_end && raster_end != output.npos && caption < details &&
          details < output.find(shell_after), "missing video preview or metadata");
  const auto between = output.substr(caption, details - caption);
  require(std::count(between.begin(), between.end(), '\n') == 1,
          "video details must be directly below the filename");
  require(estimated ? details < raster : raster_end < caption,
          "expected both caption lines beside the video preview");
}

void check_estimated(PtyProcess& process, bool batch) {
  process.expect_return(0, 2500ms, false);
  const auto& output = process.captured;
  std::size_t pos = 0;
  const char* filenames[] = {"catalog/left.png", "catalog/right.svg", "catalog/third.gif"};
  for (int i = 0; i < (batch ? 3 : 1); ++i) {
    const auto start = output.find(dcs, pos);
    const auto end = output.find(st, start);
    require(start < end && end != output.npos, "missing preview with estimated cell size");
    const auto label = output.find(filenames[i], pos);
    require(label < start, "filename must precede its own preview with estimated cell size");
    const auto after = std::string_view{output}.substr(label + std::string_view{filenames[i]}.size(),
                                                       start - label - std::string_view{filenames[i]}.size());
    require(std::count(after.begin(), after.end(), '\n') == 1,
            "expected exactly one line break from filename to image");
    pos = end + 2;
  }
}

void check_hold_interrupt(PtyProcess& process) {
  const auto first = expect_picture(process, 0, 8, 4, false, 2500ms);
  process.type("\003");
  process.expect_return(130, 1000ms);
  require(process.captured.find(dcs, first) == std::string::npos &&
          process.captured.find(cancel, first) == std::string::npos,
          "terminal hold interruption altered a completed SIXEL picture");
  std::cout << "Ctrl+C woke a frame hold and restored the shell with status 130\n";
}

void check_quit_key(PtyProcess& process, std::string_view key) {
  auto next = expect_picture(process, 0, 8, 4, false, 2500ms);
  // An arrow's Esc prefix must leave playback running.
  process.type("\033[A");
  next = expect_picture(process, next, 8, 4, false, 1000ms);
  process.type(key);
  process.expect_return(0, 1000ms);
  require(process.captured.find(dcs, next) == std::string::npos,
          "playback emitted another frame after quit");
}

void check_write_interrupt(PtyProcess& process, bool quit) {
  const auto first = process.read_through(dcs, 0, 2500ms);
  process.read_through("\"", first + 2, 400ms);
  // Leave the master unread so this striped raster fills the PTY queue.
  std::this_thread::sleep_for(120ms);
  process.type(quit ? "q" : "\003");
  process.expect_return(quit ? 0 : 130, 1500ms);
  const auto cancelled = process.captured.find(cancel, first);
  require(cancelled != std::string::npos && cancelled < process.captured.find(end_screen),
          "interruption did not close the in-progress SIXEL before restoring the terminal");
  require(process.captured.find(st, first + 2) == cancelled + 1,
          "the SIXEL picture completed before interrupt was sent");
  require(process.captured.find(dcs, first + 2) == std::string::npos,
          "output continued with another picture after interrupt");
  std::cout << "Cancelled a partial SIXEL after " << cancelled - first
            << " bytes and restored the shell with status 130\n";
}

}

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view{argv[1]} == "--input-mode") {
    termios mode{};
    if (tcgetattr(STDIN_FILENO, &mode) < 0) return 1;
    // macOS tracks pending input in its own lflag bit when ICANON changes.
    // Compare the keyboard settings, excluding the kernel's queue state.
    std::cout << (mode.c_lflag & (ICANON | ECHO | ECHONL | ISIG)) << ' '
              << int(mode.c_cc[VMIN]) << ' ' << int(mode.c_cc[VTIME]) << '\n';
    return 0;
  }
  if (argc != 4) return 2;
  try {
    const std::string_view test = argv[1];
    winsize size{30, 80, 640, 480};
    if (test == "single_narrow") size = {30, 12, 96, 480};
    if (test == "gallery_narrow") size = {30, 60, 480, 480};
    if (test == "gallery_wide") size = {30, 120, 960, 480};
    if (test.ends_with("_estimated")) size = {30, 120, 0, 0};
    PtyProcess process{argv[0], argv[2], argv[3], size, test == "probe_force"};
    if (test == "probe_force") {
      process.expect_return(0, 2500ms, false);
      require(process.captured.find("\033[c") == std::string::npos &&
              process.captured.find(dcs) != std::string::npos, "force must draw without querying");
      return 0;
    }
    if (test.starts_with("probe_")) {
      const bool silent = test == "probe_silent";
      const bool malformed = test == "probe_malformed";
      const auto response = silent ? "" : malformed ? "\033[?64;4;c" :
                            test == "probe_vt100" ? "\033[?1;4c" : "\033[?64;14;44c";
      process.reply_to_probe(response);
      process.expect_return(1, 2500ms, false, silent || malformed ?
          "could not confirm SIXEL support" : "does not advertise SIXEL support");
      return 0;
    }
    process.reply_to_probe("\033[?63;1;2;4;6c");
    if (test == "resize") check_resize(process);
    else if (test == "gallery") check_gallery(process);
    else if (test == "gallery_video_caption" || test == "gallery_video_caption_estimated")
      check_video_caption(process, test.ends_with("_estimated"));
    else if (test == "single_narrow") {
      process.expect_return(0, 2500ms, false);
      require(process.captured.find("left.png") != std::string::npos,
              "a narrow caption must keep the filename visible");
    } else if (test == "gallery_narrow" || test == "gallery_wide")
      check_gallery_width(process, test == "gallery_wide");
    else if (test == "gallery_estimated" || test == "single_estimated")
      check_estimated(process, test == "gallery_estimated");
    else if (test == "interrupt_hold") check_hold_interrupt(process);
    else if (test == "quit_q" || test == "quit_escape")
      check_quit_key(process, test == "quit_q" ? "q" : "\033");
    else if (test == "interrupt_write" || test == "quit_write")
      check_write_interrupt(process, test == "quit_write");
    else return 2;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
