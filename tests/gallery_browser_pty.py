import errno
import fcntl
import os
from pathlib import Path
import pty
import re
import select
import signal
import shutil
import struct
import subprocess
import sys
import tempfile
import termios
import time

from installed_media import read_picture


ENTER_SCREEN = b"\x1b[?1049h"
LEAVE_SCREEN = b"\x1b[?1049l"
ENABLE_MOUSE = b"\x1b[?1006h"
DISABLE_MOUSE = b"\x1b[?1006l\x1b[?1015l\x1b[?1002l\x1b[?1000l"
SHOW_CURSOR = b"\x1b[?25h"
RESULT = b"PTY-RESULT="
RASTER = re.compile(rb"\x1bP[0-9;]*q[^\x1b]*\x1b\\")


def input_mode():
    mode = termios.tcgetattr(0)
    return (mode[3] & (termios.ISIG | termios.ICANON | termios.ECHO | termios.ECHONL),
            mode[6][termios.VMIN], mode[6][termios.VTIME])


class Terminal:
    def __init__(self, program, work, arguments, redirect=False):
        self.output = b""
        self.selection = work / "selection.txt"
        self.redirect = redirect
        start_read, start_write = os.pipe()
        self.pid, self.master = pty.fork()
        if self.pid == 0:
            os.close(start_write)
            original = input_mode()
            os.read(start_read, 1)
            os.close(start_read)
            env = {**os.environ, "TERM": "xterm-256color", "SI_CELL_SIZE": "8x16"}
            if redirect:
                with self.selection.open("wb") as output:
                    result = subprocess.run([program, *arguments], cwd=work, env=env, stdout=output)
            else:
                result = subprocess.run([program, *arguments], cwd=work, env=env)
            status = result.returncode if input_mode() == original else 99
            os.write(1, RESULT + str(status).encode() + b"\n")
            os._exit(0)

        os.close(start_read)
        self.resize(80, 20)
        os.write(start_write, b"1")
        os.close(start_write)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        try:
            if self.pid and not os.waitpid(self.pid, os.WNOHANG)[0]:
                try:
                    os.killpg(self.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                os.waitpid(self.pid, 0)
        finally:
            os.close(self.master)

    def resize(self, cols, rows, measured=True):
        width, height = (cols * 8, rows * 16) if measured else (0, 0)
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, width, height))

    def send(self, keys):
        assert os.write(self.master, keys) == len(keys)

    def mouse(self, button, x, y, release=False):
        end = "m" if release else "M"
        self.send(f"\x1b[<{button};{x};{y}{end}".encode())

    def click(self, x, y):
        self.mouse(0, x, y)
        self.mouse(0, x, y, release=True)

    def receive(self, predicate):
        deadline = time.monotonic() + 4
        try:
            while not predicate(self.output):
                if not select.select([self.master], [], [], max(0, deadline - time.monotonic()))[0]:
                    raise AssertionError("timed out waiting for gallery")
                data = os.read(self.master, 65536)
                if not data:
                    raise AssertionError("gallery terminal closed")
                self.output += data
        except (OSError, AssertionError) as error:
            if isinstance(error, OSError) and error.errno != errno.EIO:
                raise
            raise AssertionError(f"{error}\nTerminal tail {self.output[-1200:]!r}") from error

    def through(self, marker, start=0):
        self.receive(lambda output: marker in output[start:])
        return self.output.index(marker, start) + len(marker)

    def pictures(self, count, start=0):
        self.receive(lambda output: len(RASTER.findall(output[start:])) >= count)
        return list(RASTER.finditer(self.output, start))[count - 1].end()

    def picture_size(self, end):
        packet = self.output[self.output.rindex(b"\x1bP", 0, end):end]
        size = re.search(rb'"\d+;\d+;(\d+);(\d+)', packet)
        assert size, packet[:80]
        return tuple(map(int, size.groups()))

    def picture_has_color(self, end, expected):
        start = self.output.rindex(b"\x1bP", 0, end)
        _, pixels = read_picture(self.output, start, self.picture_size(end))
        return all(abs(actual - reference) <= 12 for actual, reference in zip(pixels[0][0], expected))

    def confirm_sixel(self):
        self.through(b"\x1b[c")
        assert ENTER_SCREEN not in self.output
        self.send(b"\x1b[?63;1;2;4;6c")

    def finish(self, code=0, gallery=True):
        self.through(RESULT + str(code).encode() + b"\r\n")
        assert os.waitstatus_to_exitcode(os.waitpid(self.pid, 0)[1]) == 0
        self.pid = None
        entered = self.output.index(ENTER_SCREEN)
        left = self.output.index(LEAVE_SCREEN)
        result = self.output.index(RESULT)
        assert self.output.count(ENTER_SCREEN) == self.output.count(LEAVE_SCREEN) == 1
        assert b"si: " not in self.output
        if not gallery:
            assert entered < left < result and self.output[left:result] == LEAVE_SCREEN + SHOW_CURSOR
            return b""
        mouse_disabled = self.output.index(DISABLE_MOUSE, left)
        assert entered < self.output.index(ENABLE_MOUSE) < left < mouse_disabled < result
        assert SHOW_CURSOR in self.output[entered:left]
        if self.redirect:
            assert not self.output[mouse_disabled + len(DISABLE_MOUSE):result]
            return self.selection.read_bytes()
        return self.output[mouse_disabled + len(DISABLE_MOUSE):result].replace(b"\r\n", b"\n")


def make_catalog(work, fixture, names):
    folder = work / "photos"
    folder.mkdir()
    for name in names:
        path = os.fsencode(folder) + b"/" + name
        shutil.copyfile(fixture, path)
        os.utime(path, (1700000000, 1700000000))
    (folder / "not-an-image").write_text("ignore this file")
    return folder


def navigation(program, work, fixture):
    names = [f"{letter}-photo.gif".encode() for letter in "abcdefghi"]
    make_catalog(work, fixture, names)
    with Terminal(program, work, ["-i", "photos/"]) as terminal:
        terminal.confirm_sixel()
        terminal.through(b"0 selected  1-4 of 9")
        initial = terminal.pictures(4)
        assert terminal.output.count(b"\x1b[3;1H\x1bP", 0, initial) == 1
        assert terminal.output.count(b"\x1b[3;42H\x1bP", 0, initial) == 1
        assert b">[ ] a-photo.gif" in terminal.output[:initial]

        terminal.send(b" l \x1bOB")
        terminal.click(41, 5)   # Ignore the gutter between thumbnails.
        terminal.click(48, 13)  # Select d by clicking its image.
        terminal.click(48, 5)   # Unselect b.
        terminal.mouse(65, 4, 8)  # Wheel down one row.
        scrolled = terminal.pictures(4, initial)
        assert b"e-photo.gif" in terminal.output[initial:scrolled]
        terminal.click(3, 13)   # Select e after scrolling.
        terminal.mouse(0, 3, 15)
        terminal.mouse(32, 3, 7)  # Scroll with a drag/touch swipe.
        terminal.mouse(0, 3, 7, release=True)
        dragged = terminal.pictures(3, scrolled)
        assert b"i-photo.gif" in terminal.output[scrolled:dragged]

        terminal.resize(40, 11, measured=False)
        narrow = terminal.pictures(1, dragged)
        assert b"g-photo.gif" in terminal.output[dragged:narrow]
        assert b"h-photo.gif" not in terminal.output[dragged:narrow]
        terminal.resize(80, 20)
        wide = terminal.pictures(3, narrow)
        assert b"h-photo.gif" in terminal.output[narrow:wide]
        terminal.send(b"\x1bOC\rq")  # Right, mark h with Enter, and finish with q.
        selection = terminal.finish()
        assert selection == (
            b"'photos/a-photo.gif' 'photos/d-photo.gif' 'photos/e-photo.gif' 'photos/h-photo.gif'\n"
        ), selection


def thumbnail_size(program, work):
    source = work / "large.ppm"
    source.write_bytes(b"P6\n640 480\n255\n" + b"\x31\x7c\xb2" * (640 * 480))
    names = [f"{letter}-photo.ppm".encode() for letter in "abcdefghi"]
    make_catalog(work, source, names)
    with Terminal(program, work, ["-i", "--force-sixel", "photos"]) as terminal:
        initial = terminal.pictures(4)
        default_size = terminal.picture_size(initial)
        assert b"0 selected  1-4 of 9" in terminal.output[:initial]
        assert b"-/+" in terminal.output[:initial]

        terminal.click(48, 13)  # Mark d, then enlarge its thumbnail.
        terminal.send(b"+")
        enlarged = terminal.pictures(1, initial)
        assert b"1 selected  4-4 of 9" in terminal.output[initial:enlarged]
        assert b">[x] d-photo.ppm" in terminal.output[initial:enlarged]
        assert all(large > default for large, default in zip(terminal.picture_size(enlarged), default_size))

        terminal.send(b"-")
        restored = terminal.pictures(4, enlarged)
        assert terminal.picture_size(restored) == default_size
        terminal.send(b"-")
        smaller = terminal.pictures(9, restored)
        small_size = terminal.picture_size(smaller)
        assert all(small < default for small, default in zip(small_size, default_size))
        assert b"1 selected  1-9 of 9" in terminal.output[restored:smaller]
        assert b">[x] d-photo.ppm" in terminal.output[restored:smaller]

        terminal.click(60, 10)  # Select f in the new third column.
        terminal.through(b"f-photo.ppm", smaller)
        terminal.resize(60, 20)
        resized = terminal.pictures(6, smaller)
        assert terminal.picture_size(resized) == small_size
        assert b"2 selected  1-6 of 9" in terminal.output[smaller:resized]
        assert b">[x] f-photo.ppm" in terminal.output[smaller:resized]
        terminal.send(b"q")
        assert terminal.finish() == b"'photos/d-photo.ppm' 'photos/f-photo.ppm'\n"


def still_preview(program, work, fixture):
    make_catalog(work, Path(fixture).with_suffix(".ppm"), [b"still.ppm"])
    with Terminal(program, work, ["-i", "photos"]) as terminal:
        terminal.confirm_sixel()
        thumbnail = terminal.pictures(1)
        assert terminal.picture_size(thumbnail) == (8, 4)

        terminal.send(b"\rs")
        preview = terminal.pictures(1, thumbnail)
        controls = terminal.output[thumbnail:preview]
        assert b"Esc/q" in controls and b"Back" in controls
        assert terminal.picture_size(preview) == (608, 304)
        terminal.resize(50, 16)
        resized = terminal.pictures(1, preview)
        assert terminal.picture_size(resized) == (400, 200)

        terminal.send(b"\x1b")
        gallery = terminal.pictures(1, resized)
        assert b">[x] still.ppm" in terminal.output[resized:gallery]
        assert terminal.picture_size(gallery) == (8, 4)
        terminal.send(b"p")
        second_preview = terminal.pictures(1, gallery)
        assert terminal.picture_size(second_preview) == (400, 200)
        terminal.send(b"q")
        terminal.pictures(1, second_preview)
        terminal.send(b"q")
        assert terminal.finish() == b"'photos/still.ppm'\n"


def video_preview(program, work, fixture):
    make_catalog(work, Path(fixture).with_name("variable-rate.mkv"), [b"clip.mkv"])
    with Terminal(program, work, ["-i", "photos"], redirect=True) as terminal:
        terminal.confirm_sixel()
        thumbnail = terminal.pictures(1)

        terminal.send(b"\rp")
        opening_frame = terminal.pictures(1, thumbnail)
        assert terminal.picture_size(opening_frame) == (608, 304)
        terminal.send(b"q")
        gallery_label = terminal.through(b">[x] clip.mkv", opening_frame)
        gallery = terminal.pictures(1, gallery_label)
        assert terminal.picture_size(gallery) == (8, 4)

        terminal.send(b"s")
        second_frame = terminal.pictures(2, gallery)
        assert terminal.picture_size(second_frame) == (608, 304)
        gallery_label = terminal.through(b">[x] clip.mkv", second_frame)
        terminal.pictures(1, gallery_label)
        terminal.send(b"q")
        assert terminal.finish() == b"'photos/clip.mkv'\n"


def standalone_seek(program, work, fixture):
    clip = Path(fixture).with_name("seek-timeline.mkv")
    with Terminal(program, work, [str(clip)]) as terminal:
        terminal.confirm_sixel()
        frame = terminal.pictures(1)
        assert terminal.picture_has_color(frame, (255, 0, 0))
        start = terminal.through(b"\x1b[2;1H\x1b[2K00:00:00 / 00:01:40 [", frame)

        def seek(keys, label, color, after):
            terminal.send(keys)
            position = terminal.through(label, after)
            frame = terminal.output.rindex(b"\x1bP", after, position)
            packet = RASTER.match(terminal.output, frame)
            assert packet is not None and terminal.picture_has_color(packet.end(), color)
            return position

        forward = seek(b"\x1b[C", b"00:00:10 / 00:01:40 [##", (0, 255, 0), start)
        elapsed = terminal.through(b"00:00:11 / 00:01:40", forward)
        backward = seek(b"\x1b[D", b"00:00:01 / 00:01:40", (255, 0, 0), elapsed)
        seek(b"\x1b[C" * 3, b"00:01:01 / 00:01:40 [##############", (255, 255, 255), backward)
        terminal.send(b"q")
        terminal.finish(gallery=False)


def gallery_seek(program, work, fixture):
    make_catalog(work, Path(fixture).with_name("seek-timeline.mkv"), [b"seek.mkv"])
    with Terminal(program, work, ["-i", "photos"], redirect=True) as terminal:
        terminal.confirm_sixel()
        terminal.pictures(1)
        terminal.resize(40, 12)
        terminal.send(b"\rp")
        time_line = terminal.through(b"00:01:40")
        terminal.send(b"\x1bOC")
        after = time_line
        deadline = time.monotonic() + 3
        while True:
            after = terminal.pictures(1, after)
            assert time.monotonic() < deadline, "gallery seek did not land promptly"
            if terminal.picture_has_color(after, (0, 255, 0)):
                break
        terminal.send(b"\x1b")
        terminal.through(b">[x] seek.mkv", after)
        terminal.send(b"q")
        assert terminal.finish() == b"'photos/seek.mkv'\n"


def gallery_seek_under_load(program, work, fixture):
    make_catalog(work, Path(fixture).with_name("seek-overload.mp4"), [b"burst.mp4"])
    with Terminal(program, work, ["-i", "--force-sixel", "photos"]) as terminal:
        thumbnail = terminal.pictures(1)
        terminal.send(b"\rp\x1b[C")
        first = terminal.pictures(1, thumbnail)
        assert terminal.picture_has_color(first, (255, 0, 0))
        landed = terminal.pictures(1, first)
        assert terminal.picture_has_color(landed, (0, 255, 0)), "showed another pre-seek frame"
        terminal.send(b"q")
        gallery = terminal.through(b">[x] burst.mp4", landed)
        terminal.pictures(1, gallery)
        terminal.send(b"q")
        assert terminal.finish() == b"'photos/burst.mp4'\n"


def shell_round_trip(program, work, fixture):
    cwd = work / "cwd"
    cwd.mkdir()
    names = [b"a space's $file [x] !.gif", b"b-tab\tline\ncontrol\x1b\\'_\xff.gif"]
    if sys.platform == "darwin":
        names[1] = names[1].replace(b"\xff", "雪".encode())
    folder = make_catalog(work, fixture, names)
    scan = cwd / "-scan.gif"
    shutil.copyfile(fixture, scan)
    os.utime(scan, (1699999999, 1699999999))
    with Terminal(program, cwd, ["--interactive", "--", str(folder), "-scan.gif"],
                  redirect=True) as terminal:
        terminal.confirm_sixel()
        terminal.pictures(3)
        terminal.send(b" l j ")
        terminal.send(b"\x1b")
        shell_line = terminal.finish()
    assert shell_line.count(b"\n") == 1
    assert all(32 <= byte < 127 for byte in shell_line[:-1])
    script = b"set -- " + shell_line + b"printf '%s\\0' \"$@\""
    expected = [b"./-scan.gif", *[b"../photos/" + name for name in names]]
    shells = ["/bin/bash"]
    if zsh := shutil.which("zsh"):
        shells.append(zsh)
    for shell in shells:
        args = subprocess.run([os.fsencode(shell), b"-c", script], cwd=cwd, check=True, capture_output=True).stdout
        assert args.split(b"\0")[:-1] == expected, (shell, args)


def exit_key(program, work, fixture, key, code, output):
    make_catalog(work, fixture, [b"a.gif"])
    with Terminal(program, work, ["-i", "--force-sixel", "photos"]) as terminal:
        terminal.pictures(1)
        terminal.send(key)
        assert terminal.finish(code) == output


def no_terminal(program, work, fixture):
    make_catalog(work, fixture, [b"a.gif"])
    result = subprocess.run([program, "-i", "--force-sixel", "photos"], cwd=work,
                            start_new_session=True, capture_output=True)
    assert result.returncode == 1
    assert result.stdout == b""
    assert b"needs a controlling terminal" in result.stderr


if __name__ == "__main__":
    case, program, fixture, root = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="interactive-", dir=root) as folder:
        work = Path(folder)
        if case == "navigation":
            navigation(program, work, fixture)
        elif case == "thumbnail_size":
            thumbnail_size(program, work)
        elif case == "still_preview":
            still_preview(program, work, fixture)
        elif case == "video_preview":
            video_preview(program, work, fixture)
        elif case == "video_seek":
            gallery_seek(program, work, fixture)
        elif case == "video_seek_under_load":
            gallery_seek_under_load(program, work, fixture)
        elif case == "standalone_seek":
            standalone_seek(program, work, fixture)
        elif case == "escape":
            shell_round_trip(program, work, fixture)
        elif case == "q_empty":
            exit_key(program, work, fixture, b"q", 0, b"\n")
        elif case == "interrupt":
            exit_key(program, work, fixture, b" \x03", 130, b"")
        else:
            assert case == "no_terminal"
            no_terminal(program, work, fixture)
