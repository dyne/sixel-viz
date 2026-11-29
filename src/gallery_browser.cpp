#include "gallery_browser.hpp"

#include "fit.hpp"
#include "playback.hpp"
#include "terminal_playback.hpp"

#include <clay.h>
#include <termbox2.h>

extern "C" {
#include <libavutil/avstring.h>
}

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace si {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
using namespace std::chrono_literals;

constexpr std::string_view cancel_picture = "\030\033\\";
constexpr std::string_view restore_cursor = "\0338";

bool exit_key(const tb_event& event) { return event.key == TB_KEY_ESC || event.ch == 'q'; }

void check_termbox(int result, const char* action) {
  if (result != TB_OK) throw std::runtime_error(std::string{action} + ": " + tb_strerror(result));
}

volatile std::sig_atomic_t interrupted = 0;

void catch_interrupt(int) { interrupted = 1; }

void check_interrupt() {
  if (interrupted) throw PlaybackInterrupted{};
}

class Interrupts {
public:
  Interrupts() {
    interrupted = 0;
    struct sigaction handler{};
    handler.sa_handler = catch_interrupt;
    sigemptyset(&handler.sa_mask);
    for (const auto signal : signals) {
      if (sigaction(signal, &handler, &previous_[installed_]) == -1) {
        const auto error = errno;
        restore();
        throw std::system_error(error, std::generic_category(), "install gallery signal handler");
      }
      ++installed_;
    }
  }

  ~Interrupts() { restore(); }
  Interrupts(const Interrupts&) = delete;
  Interrupts& operator=(const Interrupts&) = delete;

private:
  void restore() noexcept {
    while (installed_ > 0) {
      --installed_;
      sigaction(signals[installed_], &previous_[installed_], nullptr);
    }
  }

  static constexpr int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT};
  struct sigaction previous_[std::size(signals)]{};
  std::size_t installed_ = 0;
};

class GalleryTerminal {
public:
  explicit GalleryTerminal(bool force_sixel) {
    fd_ = open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (fd_ == -1) throw std::runtime_error("the interactive gallery needs a controlling terminal");
    try {
      if (tcgetpgrp(fd_) != getpgrp()) {
        throw std::runtime_error("run the interactive gallery in the terminal foreground");
      }
      if (!force_sixel) check_sixel_terminal(fd_);
      check_interrupt();
      check_termbox(tb_init_fd(fd_), "initialize the gallery terminal");
      active_ = true;
      check_termbox(tb_set_input_mode(TB_INPUT_ESC | TB_INPUT_MOUSE), "enable gallery mouse input");
      check_termbox(tb_hide_cursor(), "hide the terminal cursor");
    } catch (...) {
      restore();
      throw;
    }
  }

  ~GalleryTerminal() { restore(); }
  GalleryTerminal(const GalleryTerminal&) = delete;
  GalleryTerminal& operator=(const GalleryTerminal&) = delete;

  Viewport viewport(Dimensions fallback) const {
    struct winsize size{};
    ioctl(fd_, TIOCGWINSZ, &size);
    return resolve_viewport({{tb_width(), tb_height()}, {size.ws_xpixel, size.ws_ypixel}, {}}, fallback);
  }

  std::optional<tb_event> event_until(TimePoint deadline) const {
    for (;;) {
      check_interrupt();
      const auto now = Clock::now();
      if (now >= deadline) return std::nullopt;
      const auto wait = deadline == TimePoint::max() ? 100ms :
          std::min(100ms, std::chrono::ceil<std::chrono::milliseconds>(deadline - now));
      if (auto event = poll_event(static_cast<int>(wait.count()))) return event;
    }
  }

  std::optional<tb_event> poll_event(int timeout) const {
    tb_event event{};
    const auto result = tb_peek_event(&event, timeout);
    check_interrupt();
    if (result == TB_ERR_NO_EVENT || result == TB_ERR_NEED_MORE ||
        ((result == TB_ERR_POLL || result == TB_ERR_READ) && tb_last_errno() == EINTR)) return std::nullopt;
    // termbox2 also returns TB_ERR for a partial UTF-8 key or end of input.
    if (result == TB_ERR && tcgetpgrp(fd_) == getpgrp()) return std::nullopt;
    check_termbox(result, "read gallery input");
    return event;
  }

  void draw_raster(int x, int y, std::string_view raster) const {
    position_raster(x, y);
    write_bytes(raster);
    write_bytes(restore_cursor);
  }

  void draw_frame(int x, int y, RgbView frame) const {
    position_raster(x, y);
    encode_sixel(frame, {
      [&](std::span<const char> bytes) {
        write_bytes({bytes.data(), bytes.size()});
        return bytes.size();
      },
      [] { return true; },
    });
    write_bytes(restore_cursor);
  }

  void cancel_frame() const { write_bytes(cancel_picture); }

private:
  void position_raster(int x, int y) const {
    // Restore the cursor after drawing pixels outside termbox2's text buffer.
    write_bytes("\0337\033[" + std::to_string(y + 1) + ";" + std::to_string(x + 1) + "H");
  }

  void restore() noexcept {
    if (active_) {
      // Cancel a partially written SIXEL sequence before leaving the screen.
      (void)write(fd_, cancel_picture.data(), cancel_picture.size());
      tb_shutdown();
    }
    close(fd_);
  }

  void write_bytes(std::string_view bytes) const {
    while (!bytes.empty()) {
      check_interrupt();
      const auto sent = write(fd_, bytes.data(), std::min<std::size_t>(bytes.size(), 4096));
      if (sent < 0 && errno == EINTR) continue;
      if (sent <= 0) {
        throw std::system_error(sent < 0 ? errno : EIO, std::generic_category(), "write gallery output");
      }
      bytes.remove_prefix(sent);
    }
  }

  int fd_ = -1;
  bool active_ = false;
};

struct Rect {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;

  bool contains(int column, int row) const {
    return x <= column && column < x + width && y <= row && row < y + height;
  }
};

Rect bounds(Clay_ElementId id) {
  const auto box = Clay_GetElementData(id).boundingBox;
  const int x = std::lround(box.x);
  const int y = std::lround(box.y);
  return {x, y, static_cast<int>(std::lround(box.x + box.width)) - x,
                static_cast<int>(std::lround(box.y + box.height)) - y};
}

struct Grid {
  Rect header;
  Rect footer;
  std::vector<Rect> tiles;
  std::size_t columns = 1;
  std::size_t rows = 1;
};

constexpr Dimensions tile_sizes[] = {{16, 4}, {26, 5}, {40, 8}, {60, 12}, {80, 16}};
constexpr std::size_t default_tile_size_index = 2;

class GalleryLayout {
public:
  explicit GalleryLayout(Dimensions size)
      : arena_(Clay_MinMemorySize()), previous_(Clay_GetCurrentContext()) {
    if (!Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(arena_.size(), arena_.data()),
        {static_cast<float>(size.width), static_cast<float>(size.height)}, {layout_error, &failed_}) ||
        failed_) {
      Clay_SetCurrentContext(previous_);
      throw std::runtime_error("could not initialize Clay gallery layout");
    }
  }

  ~GalleryLayout() { Clay_SetCurrentContext(previous_); }

  Grid arrange(Dimensions size, std::size_t files, Dimensions tile_size) {
    constexpr int gap = 1;
    const bool chrome = size.height >= 4;
    const int body = size.height - (chrome ? 2 : 0);
    const int height = chrome ? std::min(body, tile_size.height) : 1;
    Grid grid;
    // Only visible tiles enter the layout. Bound the raster work for unusually
    // large terminals, while allowing the viewport to reach every file.
    grid.columns = std::min<std::size_t>(files, std::clamp(size.width / tile_size.width, 1, 24));
    const auto file_rows = (files - 1) / grid.columns + 1;
    grid.rows = std::min<std::size_t>(file_rows, std::clamp((body + gap) / (height + gap), 1, 24));

    Clay_SetLayoutDimensions({static_cast<float>(size.width), static_cast<float>(size.height)});
    Clay_BeginLayout();
    CLAY(CLAY_ID("Gallery"), {.layout = {
        .sizing = {CLAY_SIZING_GROW(), CLAY_SIZING_GROW()}, .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
      if (chrome) {
        CLAY(CLAY_ID("Selection"), {.layout = {.sizing = {CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(1)}}}) {}
      }
      CLAY(CLAY_ID("Grid"), {.layout = {.sizing = {CLAY_SIZING_GROW(), CLAY_SIZING_GROW()},
          .childGap = gap, .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
        for (std::size_t row = 0; row < grid.rows; ++row) {
          CLAY(CLAY_IDI("Row", row), {.layout = {
              .sizing = {CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(static_cast<float>(height))},
              .childGap = gap}}) {
            for (std::size_t column = 0; column < grid.columns; ++column) {
              const auto slot = row * grid.columns + column;
              CLAY(CLAY_IDI("Tile", slot), {.layout = {.sizing = {CLAY_SIZING_GROW(), CLAY_SIZING_GROW()}}}) {}
            }
          }
        }
      }
      if (chrome) {
        CLAY(CLAY_ID("Controls"), {.layout = {.sizing = {CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(1)}}}) {}
      }
    }
    Clay_EndLayout(0.0f);
    if (failed_) throw std::runtime_error("could not lay out the gallery");
    if (chrome) {
      grid.header = bounds(CLAY_ID("Selection"));
      grid.footer = bounds(CLAY_ID("Controls"));
    }
    const auto slots = grid.rows * grid.columns;
    grid.tiles.reserve(slots);
    for (std::size_t slot = 0; slot < slots; ++slot) grid.tiles.push_back(bounds(CLAY_IDI("Tile", slot)));
    return grid;
  }

private:
  static void layout_error(Clay_ErrorData error) { *static_cast<bool*>(error.userData) = true; }

  std::vector<std::byte> arena_;
  Clay_Context* previous_;
  bool failed_ = false;
};

void draw_label(Rect box, std::string_view text, uintattr_t style) {
  const auto* next = reinterpret_cast<const std::uint8_t*>(text.data());
  const auto* end = next + text.size();
  for (int x = box.x; x < box.x + box.width && next != end;) {
    const auto* start = next;
    std::int32_t ch = -1;
    const auto status = av_utf8_decode(&ch, &next, end, 0);
    if (next == start) ++next;
    int width = status < 0 || ch < 32 || (ch >= 127 && ch < 160) ? -1 : tb_wcwidth(ch);
    if (width < 0) {
      ch = '?';
      width = 1;
    }
    if (x + width > box.x + box.width) break;
    if (width > 0) check_termbox(tb_set_cell(x, box.y, ch, style, TB_DEFAULT), "draw gallery label");
    x += width;
  }
}

class MediaPreview {
public:
  MediaPreview(const GalleryTerminal& terminal, Dimensions cell_size)
      : terminal_(terminal), cell_size_(cell_size), view_(terminal.viewport(cell_size)) {}

  void show(const fs::path& path) {
    try {
      play(path);
    } catch (const PlaybackQuit&) {
      // The gallery still owns the terminal and its selection.
    } catch (const std::runtime_error& error) {
      terminal_.cancel_frame();
      clear(error.what());
      wait(TimePoint::max(), nullptr, error.what());
    }
  }

private:
  void play(const fs::path& path) {
    MediaDecoder decoder(path);
    const bool video = decoder.is_video();
    if (video) {
      decoder.set_video_fit([&](Dimensions source, AVRational sar) {
        return fit_dimensions(source, sar, view_.usable_pixels);
      });
    }
    auto first = decoder.next_frame();
    if (!first) throw std::runtime_error("Media has no displayable frame");
    if (auto second = decoder.next_frame()) {
      const auto hold = [&](TimePoint deadline, const DisplayFrame& frame) {
        if (!wait(deadline, &frame)) throw PlaybackQuit{};
      };
      if (video) {
        play_video(decoder, std::move(*first), std::move(second), {
          [&] { poll_video_input(); },
          [&] { return seek_keys_.take(); },
          [&](const DisplayFrame& frame, PlaybackProgress progress) {
            progress_ = progress;
            draw(frame);
          },
          [&](PlaybackProgress progress) {
            progress_ = progress;
            draw_progress();
          },
          hold,
        });
      } else {
        const PlaybackClock clock{Clock::now, hold};
        play_once(std::move(*first), std::move(second), decoder.frame_rate(),
            [&] { check_interrupt(); return decoder.next_frame(); },
            [&](const DisplayFrame& frame) { draw(frame); }, &clock);
      }
      return;
    }
    draw(*first);
    wait(TimePoint::max(), &*first);
  }

  bool handle_input(const tb_event& event, bool seek_enabled) {
    if (event.type == TB_EVENT_KEY) {
      if (event.key == TB_KEY_CTRL_C) throw PlaybackInterrupted{};
      if (exit_key(event)) return false;
      if (seek_enabled && (event.key == TB_KEY_ARROW_LEFT || event.key == TB_KEY_ARROW_RIGHT)) {
        seek_keys_.press(event.key == TB_KEY_ARROW_LEFT ? SeekDirection::backward :
            SeekDirection::forward, Clock::now());
      }
    } else if (event.type == TB_EVENT_RESIZE) {
      view_ = terminal_.viewport(cell_size_);
      raster_size_.reset();
    }
    return true;
  }

  void poll_video_input() {
    // Overdue frames skip the timed wait. Read keys between decodes as well.
    while (const auto event = terminal_.poll_event(0)) {
      if (!handle_input(*event, true)) throw PlaybackQuit{};
    }
  }

  bool wait(TimePoint deadline, const DisplayFrame* frame, std::string_view error = {}) {
    if (frame && !raster_size_) draw(*frame);
    const auto handle = [&](const tb_event& event) {
      if (!handle_input(event, frame && progress_)) return false;
      if (event.type == TB_EVENT_RESIZE) {
        if (frame) draw(*frame);
        else clear(error);
      }
      return true;
    };
    while (const auto event = terminal_.event_until(deadline)) {
      if (!handle(*event)) return false;
      if (seek_keys_.pending()) {
        while (const auto queued = terminal_.poll_event(0)) {
          if (!handle(*queued)) return false;
        }
        return true;
      }
    }
    return true;
  }

  void clear(std::string_view error = {}) {
    check_termbox(tb_invalidate(), "clear media preview");
    check_termbox(tb_clear(), "clear preview text");
    progress_text_.clear();
    if (!error.empty()) draw_label({0, 0, view_.cells.width, 1}, error, TB_BOLD);
    if (view_.cells.height > 1 && (!progress_ || !error.empty())) {
      draw_label({0, view_.cells.height - 1, view_.cells.width, 1}, "Esc/q Back", TB_DEFAULT);
    }
    check_termbox(tb_present(), "show media preview controls");
  }

  void draw(const DisplayFrame& frame) {
    const auto raster = fit_frame(frame, view_.usable_pixels, scaled_, FitMode::contain);
    const Dimensions size{static_cast<int>(raster.width), static_cast<int>(raster.height)};
    if (!raster_size_ || raster_size_->width != size.width || raster_size_->height != size.height) {
      clear();
      raster_size_ = size;
    }
    const auto center = [](int spare_pixels, int cells, int pixels) {
      return static_cast<int>(static_cast<std::int64_t>(spare_pixels) * cells / (2LL * pixels));
    };
    const int x = center(view_.usable_pixels.width - size.width, view_.cells.width, view_.pixels.width);
    const int y = center(view_.usable_pixels.height - size.height, view_.cells.height, view_.pixels.height);
    terminal_.draw_frame(x, y, raster);
    progress_row_ = playback_status_row(view_, size.height, y);
    draw_progress();
  }

  void draw_progress() {
    if (!progress_ || !raster_size_ || view_.cells.height < 2) return;
    auto text = playback_status(*progress_, view_.cells.width - 1);
    if (text == progress_text_) return;
    const auto old_width = progress_text_.size();
    progress_text_ = text;
    if (text.size() < old_width) text.resize(old_width, ' ');
    draw_label({0, progress_row_, view_.cells.width, 1}, text, TB_DEFAULT);
    check_termbox(tb_present(), "show playback progress");
  }

  const GalleryTerminal& terminal_;
  Dimensions cell_size_;
  Viewport view_;
  std::optional<Dimensions> raster_size_;
  SeekKeys seek_keys_;
  std::optional<PlaybackProgress> progress_;
  std::string progress_text_;
  int progress_row_ = 0;
  std::vector<std::uint8_t> scaled_;
};

Dimensions thumbnail_bounds(const Viewport& view, Rect tile, int preferred_tile_width) {
  constexpr int default_max_thumbnail = 384;
  const int max_thumbnail = default_max_thumbnail * preferred_tile_width / tile_sizes[default_tile_size_index].width;
  const int width = std::max(1, tile.width - (view.approximate && tile.width > 1 ? 1 : 0));
  const int height = tile.height - 1;
  const auto pixels = [max_thumbnail](int cells, int terminal_cells, int terminal_pixels) {
    const auto span = static_cast<std::int64_t>(cells) * terminal_pixels / terminal_cells;
    return static_cast<int>(std::clamp<std::int64_t>(span, 1, max_thumbnail));
  };
  return {pixels(width, view.cells.width, view.pixels.width),
          pixels(height, view.cells.height, view.pixels.height)};
}

struct Preview {
  Dimensions size;
  std::string raster;
};

enum class BrowserAction { browse, relayout, preview, exit };

class Browser {
public:
  explicit Browser(std::span<const fs::path> paths) : paths_(paths), marked_(paths.size()) {}

  const std::vector<bool>& marked() const { return marked_; }
  const fs::path& focused_path() const { return paths_[focus_]; }
  Dimensions tile_size() const { return tile_sizes[tile_size_index_]; }

  void resize(Grid grid) {
    const auto first = first_index();
    grid_ = std::move(grid);
    first_row_ = std::min(first / grid_.columns, last_page());
    reveal_focus();
    previews_.clear();
    press_.reset();
  }

  void draw(const GalleryTerminal& terminal, const Viewport& view, bool redraw, ThumbnailRenderer render) {
    const auto first = first_index();
    const auto end = std::min(first + grid_.tiles.size(), paths_.size());
    if (redraw) {
      check_termbox(tb_invalidate(), "clear gallery thumbnails");
      previews_.erase(previews_.begin(), previews_.lower_bound(first));
      previews_.erase(previews_.lower_bound(end), previews_.end());
    }
    check_termbox(tb_clear(), "clear gallery text");
    if (grid_.header.height > 0) {
      const auto status = std::to_string(mark_count_) + " selected  " + std::to_string(first + 1) +
          "-" + std::to_string(end) + " of " + std::to_string(paths_.size());
      draw_label(grid_.header, status, TB_BOLD);
      constexpr std::string_view help = "Arrows/hjkl Move  Enter/Space/Click Select  -/+ Size  p/s Preview  Esc/q Done";
      constexpr std::string_view short_help = "Enter Select  -/+ Size  p/s Preview  Esc/q Done";
      draw_label(grid_.footer, grid_.footer.width >= static_cast<int>(help.size()) ? help :
          grid_.footer.width >= static_cast<int>(short_help.size()) ? short_help : "Enter  -/+  p/s  q", TB_DEFAULT);
    }
    for (std::size_t index = first; index < end; ++index) {
      const auto tile = grid_.tiles[index - first];
      const bool focused = index == focus_;
      const auto style = focused ? TB_REVERSE : TB_DEFAULT;
      if (tile.width < 4) {
        draw_label(tile, marked_[index] ? "x" : "o", style);
        continue;
      }
      std::string label = focused ? ">[" : " [";
      label += marked_[index] ? "x] " : " ] ";
      label += paths_[index].filename().native();
      draw_label(tile, label, style);
    }
    check_termbox(tb_present(), "show gallery text");
    if (!redraw) return;

    for (std::size_t index = first; index < end; ++index) {
      check_interrupt();
      const auto tile = grid_.tiles[index - first];
      if (tile.height < 2) continue;
      const auto size = thumbnail_bounds(view, tile, tile_size().width);
      const auto& preview = thumbnail(index, size, render);
      if (!preview.raster.empty()) terminal.draw_raster(tile.x, tile.y + 1, preview.raster);
    }
  }

  BrowserAction handle_key(const tb_event& event) {
    if (event.key == TB_KEY_CTRL_C) throw PlaybackInterrupted{};
    if (exit_key(event)) return BrowserAction::exit;
    if (event.ch == '-' && tile_size_index_ > 0) {
      --tile_size_index_;
      return BrowserAction::relayout;
    }
    if (event.ch == '+' && tile_size_index_ + 1 < std::size(tile_sizes)) {
      ++tile_size_index_;
      return BrowserAction::relayout;
    }
    if (event.ch == 'p' || event.ch == 's') {
      press_.reset();
      return BrowserAction::preview;
    }
    if (event.key == TB_KEY_ENTER || event.key == TB_KEY_SPACE || event.ch == ' ') {
      toggle(focus_);
      return BrowserAction::browse;
    }
    if ((event.key == TB_KEY_ARROW_LEFT || event.ch == 'h') && focus_ % grid_.columns > 0) --focus_;
    if ((event.key == TB_KEY_ARROW_RIGHT || event.ch == 'l') &&
        (focus_ + 1) % grid_.columns > 0 && focus_ + 1 < paths_.size()) ++focus_;
    if (event.key == TB_KEY_ARROW_UP || event.ch == 'k') move_rows(-1);
    if (event.key == TB_KEY_ARROW_DOWN || event.ch == 'j') move_rows(1);
    if (event.key == TB_KEY_PGUP) move_rows(-static_cast<int>(grid_.rows));
    if (event.key == TB_KEY_PGDN) move_rows(static_cast<int>(grid_.rows));
    return BrowserAction::browse;
  }

  void handle_mouse(const tb_event& event) {
    if (event.key == TB_KEY_MOUSE_WHEEL_UP || event.key == TB_KEY_MOUSE_WHEEL_DOWN) {
      press_.reset();
      scroll(event.key == TB_KEY_MOUSE_WHEEL_UP ? -1 : 1);
    } else if (event.key == TB_KEY_MOUSE_LEFT && !(event.mod & TB_MOD_MOTION)) {
      press_ = Press{hit(event.x, event.y), event.y, false};
    } else if (event.key == TB_KEY_MOUSE_LEFT && press_) {
      const int step = std::max(1, grid_.tiles.front().height / 2);
      const int rows = (press_->y - event.y) / step;
      if (rows != 0) {
        press_->dragged = true;
        press_->y = event.y;
        scroll(rows);
      }
    } else if (event.key == TB_KEY_MOUSE_RELEASE && press_) {
      if (press_->index && !press_->dragged && press_->index == hit(event.x, event.y)) {
        focus_ = *press_->index;
        toggle(focus_);
      }
      press_.reset();
    }
  }

  std::size_t first_index() const { return first_row_ * grid_.columns; }

private:
  const Preview& thumbnail(std::size_t index, Dimensions size, ThumbnailRenderer render) {
    auto [entry, fresh] = previews_.try_emplace(index);
    auto& preview = entry->second;
    if (fresh || preview.size.width != size.width || preview.size.height != size.height) {
      preview = {size, {}};
      const SixelSink sink{[&](std::span<const char> bytes) {
        check_interrupt();
        preview.raster.append(bytes.data(), bytes.size());
        return bytes.size();
      }, [] { return true; }};
      try {
        render(paths_[index], size, sink);
      } catch (const std::runtime_error&) {
        // The file may have changed since the scan. Keep its label and the
        // surrounding gallery usable.
        preview.raster.clear();
      }
    }
    return preview;
  }

  std::size_t last_page() const {
    return (paths_.size() - 1) / grid_.columns + 1 - grid_.rows;
  }

  void reveal_focus() {
    const auto row = focus_ / grid_.columns;
    if (row < first_row_) first_row_ = row;
    if (row >= first_row_ + grid_.rows) first_row_ = row + 1 - grid_.rows;
  }

  void move_rows(int rows) {
    const auto next = static_cast<std::int64_t>(focus_ / grid_.columns) + rows;
    const auto row = static_cast<std::size_t>(
        std::clamp<std::int64_t>(next, 0, (paths_.size() - 1) / grid_.columns));
    focus_ = std::min(row * grid_.columns + focus_ % grid_.columns, paths_.size() - 1);
    reveal_focus();
  }

  void toggle(std::size_t index) {
    if (marked_[index]) --mark_count_;
    else ++mark_count_;
    marked_[index].flip();
  }

  void scroll(int rows) {
    const auto next = static_cast<std::int64_t>(first_row_) + rows;
    first_row_ = std::clamp<std::int64_t>(next, 0, last_page());
    const auto focus_row = std::clamp(focus_ / grid_.columns, first_row_, first_row_ + grid_.rows - 1);
    focus_ = std::min(focus_row * grid_.columns + focus_ % grid_.columns, paths_.size() - 1);
  }

  std::optional<std::size_t> hit(int x, int y) const {
    for (std::size_t slot = 0; slot < grid_.tiles.size(); ++slot) {
      const auto index = first_index() + slot;
      if (index < paths_.size() && grid_.tiles[slot].contains(x, y)) return index;
    }
    return std::nullopt;
  }

  struct Press {
    std::optional<std::size_t> index;
    int y;
    bool dragged;
  };

  std::span<const fs::path> paths_;
  std::vector<bool> marked_;
  std::size_t mark_count_ = 0;
  std::size_t focus_ = 0;
  std::size_t first_row_ = 0;
  std::size_t tile_size_index_ = default_tile_size_index;
  Grid grid_;
  std::map<std::size_t, Preview> previews_;
  std::optional<Press> press_;
};

bool needs_byte_escape(unsigned char byte) { return byte < 32 || byte >= 127; }

std::string shell_quote(std::string_view path) {
  const bool escape_bytes = std::ranges::any_of(path, needs_byte_escape);
  std::string quoted = escape_bytes ? "$'" : "'";
  for (const unsigned char byte : path) {
    if (needs_byte_escape(byte)) {
      quoted += '\\';
      quoted += static_cast<char>('0' + (byte >> 6));
      quoted += static_cast<char>('0' + ((byte >> 3) & 7));
      quoted += static_cast<char>('0' + (byte & 7));
    } else if (byte == '\'') {
      quoted += escape_bytes ? "\\'" : "'\\''";
    } else {
      if (escape_bytes && byte == '\\') quoted += '\\';
      quoted += static_cast<char>(byte);
    }
  }
  return quoted + '\'';
}

void print_selection(std::span<const fs::path> paths, const std::vector<bool>& marked, const fs::path& cwd) {
  std::string line;
  for (std::size_t i = 0; i < paths.size(); ++i) {
    if (!marked[i]) continue;
    auto path = paths[i].is_absolute() ? paths[i].lexically_relative(cwd) : paths[i];
    if (path.native().starts_with('-')) path = fs::path{"."} / path;
    if (!line.empty()) line += ' ';
    line += shell_quote(path.native());
  }
  std::cout << line << '\n' << std::flush;
  if (!std::cout) throw std::runtime_error("could not write the gallery selection");
}

}

void browse_gallery(std::span<const fs::path> paths, Dimensions cell_size,
                    bool force_sixel, ThumbnailRenderer render) {
  const auto cwd = fs::current_path();
  Browser browser(paths);
  {
    const Interrupts interrupts;
    const GalleryTerminal terminal(force_sixel);
    auto view = terminal.viewport(cell_size);
    GalleryLayout layout(view.cells);
    const auto relayout = [&] { browser.resize(layout.arrange(view.cells, paths.size(), browser.tile_size())); };
    relayout();
    browser.draw(terminal, view, true, render);
    while (const auto event = terminal.event_until(TimePoint::max())) {
      const auto previous = browser.first_index();
      bool redraw = event->type == TB_EVENT_RESIZE;
      if (redraw) {
        view = terminal.viewport(cell_size);
        relayout();
      } else if (event->type == TB_EVENT_KEY) {
        const auto action = browser.handle_key(*event);
        if (action == BrowserAction::exit) break;
        if (action == BrowserAction::relayout) {
          relayout();
          redraw = true;
        } else if (action == BrowserAction::preview) {
          MediaPreview(terminal, cell_size).show(browser.focused_path());
          const auto resized = terminal.viewport(cell_size);
          const bool cells_changed = resized.cells.width != view.cells.width || resized.cells.height != view.cells.height;
          view = resized;
          if (cells_changed) relayout();
          redraw = true;
        }
      } else if (event->type == TB_EVENT_MOUSE) {
        browser.handle_mouse(*event);
      }
      browser.draw(terminal, view, redraw || browser.first_index() != previous, render);
    }
  }
  print_selection(paths, browser.marked(), cwd);
}

}
