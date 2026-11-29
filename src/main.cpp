#include "build_version.hpp"
#include "gallery.hpp"
#include "sixel.hpp"
#include "terminal.hpp"
#include "terminal_playback.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <csignal>
#endif

extern "C" {
#include <libavutil/avutil.h>
#include <libavutil/log.h>
}

namespace {
constexpr int media_error = 1;
constexpr int usage_error = 2;
constexpr int interrupted_error = 130;
constexpr auto usage = "Usage: si [-i] [--force-sixel] [--] INPUT...\n"
                       "       si --help\n"
                       "       si --version\n";
constexpr auto help = R"(
View local images and play videos in a SIXEL-capable terminal.
Each INPUT can be a file, folder, or wildcard pattern.

Options:
  -i, --interactive  Browse thumbnails and print selected paths on exit (Linux/macOS).
  --force-sixel       Skip the terminal capability check.
  --help              Show this help.
  --version           Show the build and component versions.
  --                  Treat the following arguments as paths, even if they start with '-'.

A single video or animated GIF plays silently once. Press q or Esc to quit, or Ctrl+C to interrupt.
Video playback shows elapsed time, duration and a progress bar below the picture.
Press Left or Right to seek 10 seconds. Rapid repeats increase the jump up to 60 seconds.
Folders are scanned one level deep. Gallery columns fit the terminal width.
In the interactive gallery, move with arrows or hjkl and select with Enter, Space or click.
Press - for smaller thumbnails and + for larger ones.
Press p or s for a full-terminal preview. Esc or q returns from the preview.
From the gallery, Esc or q exits and prints the selected paths.
Quote patterns you want si to expand. Patterns support *, ?, and bracket sets.
Set SI_CELL_SIZE=WIDTHxHEIGHT to override the estimated terminal cell size.

Examples:
  si photo.jpg
  si photos/
  si -i photos/
  si 'photos/*.jpg'
)";

#ifdef _WIN32
using Argument = std::wstring_view;
constexpr Argument help_option = L"--help";
constexpr Argument version_option = L"--version";
constexpr Argument force_option = L"--force-sixel";
constexpr Argument interactive_option = L"--interactive";
constexpr Argument interactive_short = L"-i";
constexpr Argument end_options = L"--";
#else
using Argument = std::string_view;
constexpr Argument help_option = "--help";
constexpr Argument version_option = "--version";
constexpr Argument force_option = "--force-sixel";
constexpr Argument interactive_option = "--interactive";
constexpr Argument interactive_short = "-i";
constexpr Argument end_options = "--";
#endif

void prepare_stdout() {
#ifdef _WIN32
  const int descriptor = _fileno(stdout);
  if (descriptor < 0 || _setmode(descriptor, _O_BINARY) == -1) {
    throw std::runtime_error("could not set stdout to binary mode");
  }
#else
  if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
    throw std::runtime_error("could not configure stdout pipe handling");
  }
#endif
}

std::size_t write_stdout(std::span<const char> data) {
  while (true) {
    errno = 0;
    const auto written = std::fwrite(data.data(), 1, data.size(), stdout);
    if (!std::ferror(stdout)) return written;
    const int error = errno;
    if (error != EINTR) {
      throw std::system_error(error ? error : EIO, std::generic_category(), "write SIXEL output");
    }
    std::clearerr(stdout);
    if (written > 0) return written;
  }
}

int run(int argc, const Argument::value_type* const* argv) {
  if (argc == 2 && Argument{argv[1]} == help_option) {
    std::cout << si::banner << "\n\n" << usage << help;
    return 0;
  }
  if (argc == 2 && Argument{argv[1]} == version_option) {
    std::cout << si::banner << '\n'
              << "Dyne musl SDK: " << si::musl_sdk_version << '\n'
              << "FFmpeg: " << av_version_info() << '\n'
              << "libsixel: " << si::sixel_version() << '\n';
    return 0;
  }

  std::cerr << si::banner << '\n';
  int operand_index = 1;
  bool force_sixel = false;
  bool interactive = false;
  for (; operand_index < argc; ++operand_index) {
    const Argument option{argv[operand_index]};
    if (!force_sixel && option == force_option) {
      force_sixel = true;
    } else if (!interactive && (option == interactive_option || option == interactive_short)) {
      interactive = true;
    } else {
      break;
    }
  }
  const bool options_ended = operand_index < argc && Argument{argv[operand_index]} == end_options;
  if (options_ended) ++operand_index;
  if (argc <= operand_index) {
    std::cerr << usage;
    return usage_error;
  }
  for (int i = operand_index; i < argc; ++i) {
    const Argument operand{argv[i]};
    if (operand.empty() || (!options_ended && operand.starts_with('-'))) {
      std::cerr << usage;
      return usage_error;
    }
  }

  const char* cell_setting = std::getenv("SI_CELL_SIZE");
  const auto cell_size = cell_setting ? si::parse_cell_size(cell_setting) :
                                       std::optional{si::default_cell_size};
  if (!cell_size) {
    std::cerr << "si: SI_CELL_SIZE must be WIDTHxHEIGHT in positive integer pixels\n"
              << usage;
    return usage_error;
  }
  try {
    std::vector<std::filesystem::path> paths;
    paths.reserve(argc - operand_index);
    for (int i = operand_index; i < argc; ++i) paths.emplace_back(Argument{argv[i]});
    av_log_set_level(AV_LOG_QUIET);
    prepare_stdout();
    if (interactive) return si::display_interactive_gallery(paths, *cell_size, force_sixel);
    if (!force_sixel) si::check_sixel_output();
    const si::SixelSink sink{write_stdout, [] { return std::fflush(stdout) == 0; }};
    return si::display_gallery(paths, *cell_size, sink);
  } catch (const si::PlaybackQuit&) {
    return 0;
  } catch (const si::PlaybackInterrupted&) {
    return interrupted_error;
  } catch (const std::exception& error) {
    si::report_diagnostic(error.what());
    return media_error;
  }
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
  return run(argc, argv);
}
#else
int main(int argc, char** argv) {
  return run(argc, argv);
}
#endif
