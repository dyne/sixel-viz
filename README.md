# sixel-viz

`si` puts photos and video in your terminal using SIXEL. Open a file on its own
or browse a folder of images and video previews in a grid that fits the terminal.

**It works over SSH.** Install `si` on the remote machine where your files are,
log in and run `si photos/`. The only display requirement on your computer
is a terminal with SIXEL support. An ordinary SSH session carries the pictures,
even when the remote machine has no desktop. On a Linux desktop, you can
[start xterm in VT340 mode](#check-rendering-in-a-terminal) before connecting.

[Project homepage and user guide](https://dyne.org/sixel-viz/)

## Install si

### Apple silicon macOS

In Terminal, run this command to install or update `si` and use it immediately:

```sh
curl -fsSL https://dyne.org/sixel-viz/install.sh | bash && export PATH="$HOME/.local/bin:$PATH"
```

With the default zsh shell, the installer adds `~/.local/bin` to your zsh startup file if it is missing from `PATH`. Future terminal windows can then run `si`. The install includes FFmpeg, libsixel and their runtime libraries. No Homebrew or administrator access is needed.

### Linux

```sh
curl -fsSL https://dyne.org/sixel-viz/install.sh | bash
```

Run `~/.local/bin/si` directly or put `~/.local/bin` on your `PATH` to use `si` from any directory.

On both platforms, `~/.local/bin/si` launches the executable in `~/.local/lib/sixel-viz/current/`. Set `SI_PREFIX` to choose a different install prefix and add its `bin/` directory to your `PATH`.

### Windows x86-64

In PowerShell, download and run the installer:

```powershell
$installer = Join-Path $env:TEMP 'sixel-viz-install.ps1'
Invoke-WebRequest -UseBasicParsing https://dyne.org/sixel-viz/install.ps1 -OutFile $installer
powershell -NoProfile -ExecutionPolicy Bypass -File $installer
```

Run the installed command with `& "$env:LOCALAPPDATA\sixel-viz\current\si.exe" --version`. If you set `SI_PREFIX`, the executable is in its `current\` directory instead.

### Update an existing installation

Rerun the same installer. It checks the downloaded archive against the release's SHA-256 checksum, a fingerprint calculated from the file's contents. A mismatch stops the update and leaves the installed copy in place. After verification, the installer replaces the executable and its bundled libraries. It also removes earlier installations stored in checksum-named directories under the same prefix.

### Install from an archive

Download an archive for your machine from the [latest release](https://github.com/dyne/sixel-viz/releases/latest).
Each release includes a `SHA256SUMS.txt` file.

| Platform | Archive contents |
| --- | --- |
| Linux | A static `si` binary for x86-64, AArch64, 32-bit ARM hard-float, or RISC-V 64-bit |
| macOS | `si` for Apple silicon, with its runtime libraries in `lib/` |
| Windows | `si.exe` for x86-64, with its runtime DLLs |

Extract the archive, then run `./si photo.jpg` in a SIXEL-capable terminal.
Keep `si-magic.mgc` beside the executable. On macOS, also keep `lib/` beside
`si`. On Windows, keep the DLLs beside `si.exe`
and run `.\si.exe photo.jpg` in PowerShell.

## Use si

```sh
si photo.jpg
si clip.mp4
si photos/
si -i photos/
si 'photos/*.jpg'
si 'first photo.jpg' 'second photo.jpg'
```

A single video or animated GIF plays silently once. Press `q` or `Esc` to stop
playback and return to the shell immediately. Ctrl+C also interrupts playback. For a folder, `si` shows the media files
one level deep. Folders, wildcard matches, and lists of files show the oldest files first.
The gallery fits one preview column per 40 terminal cells, with at least one
column. An 80-cell window fits two columns and a 120-cell window fits three.
Batch videos show a frame at about 10% of the clip with a play symbol. When the timing or seek is unavailable, `si` uses the first frame.
File contents determine whether `si` tries to open an image or video.
Folder and wildcard scans skip unsupported files. Passing an unsupported file
directly reports its detected type.

During video playback, `si` shows `HH:MM:SS / HH:MM:SS` and a progress bar
below the picture. Press Left or Right to jump ten seconds backward or
forward. Holding an arrow increases the jumps up to sixty seconds. The same
controls work in video previews from the gallery.

### Interactive gallery

Run `si -i photos/` on Linux or macOS to keep a thumbnail grid open while you
browse. Click a thumbnail or press Enter or Space to toggle its selection. Move with
the arrows or `h`/`j`/`k`/`l`, and scroll with the mouse wheel, drag, or Page
Up/Down. Tap and swipe work in terminals that forward touch as mouse events.
Press `-` for smaller thumbnails or `+` for larger ones. The grid reflows to fit.

Press `p` or `s` to open the focused item at full terminal size. Videos and
animated images play once, silently. Esc or `q` takes you back to the gallery.

From the gallery, Esc or `q` closes it and prints one line of selected paths
in gallery order, relative to your working directory. Paste the line after a
command in Bash or Zsh. It uses single quotes and escapes unusual bytes so
spaces, apostrophes, and even newlines survive. Redirect stdout with
`si -i photos/ > selection.txt` to save the line while browsing in the terminal.

### Static gallery captions

A caption shows the capture date, or the file's modification date, followed
by its size and a path relative to the current directory. Sizes use B, K, M,
and G in steps of 1024. In a terminal with measured pixel dimensions, the caption sits on
the first text row below the preview. When pixel dimensions are unavailable,
or the terminal is too short for cursor positioning, it sits immediately above.
The next preview goes into the shortest column. Resizing the terminal changes
the layout for previews that have yet to be drawn.
Video captions add the frame size and total duration on the next line.

```text
03/02/01 1.5M photos/clip.mp4
size 1920 x 1080 - length 00:02:34

```

Quote paths with spaces. Quote a pattern if you want `si` to expand it.
Patterns support `*`, `?`, and bracket sets or ranges. Use `--` before a
filename that starts with a hyphen. Run `si --help` for options and examples.
`si --version` shows the build version and the versions of FFmpeg, libsixel
and the Dyne musl SDK. The startup banner goes to stderr during media runs,
so redirected stdout carries the SIXEL output in the static gallery and playback modes.

### Terminal size and redirected output

Before drawing, `si` asks the terminal whether it supports SIXEL. This also
works over SSH. If the terminal omits SIXEL from its reply or doesn't answer,
`si` exits with status 1 before sending the image. If you know your terminal
can display SIXEL, use `si --force-sixel photo.jpg` to skip the check.
The static gallery and playback modes skip the check when writing SIXEL to a file or pipe.

`si` fits images to the terminal and leaves room for the shell prompt. When
the terminal reports only rows and columns, `si` estimates each cell at
8 × 16 pixels. Set `SI_CELL_SIZE=10x20` to try a different cell size. The
setting takes whole pixels in `WIDTHxHEIGHT` form.

During playback, `si` refits the picture when you resize the window and
restores the shell screen when playback ends. With redirected stdout, a single
still keeps its native display size and motion writes every frame without
pacing. Redirected batches use rows in an estimated 80-column grid. A narrow terminal column
shows just the filename if the full caption would overflow. Redirected captions
include the full paths.

Each decoded frame and each output raster can contain up to 64 million pixels
(width × height). This includes the raster produced when correcting the pixel
aspect ratio. An 8K UHD frame (7680 × 4320) fits within the limit.

Usage errors exit with status 2. Media or output errors exit with status 1 and
write a message to stderr. Quitting with `q` or `Esc` exits with status 0. Ctrl+C exits with status 130.

## Build the static Linux release

The [release workflow](.github/workflows/release.yml) uses the
[Dyne musl toolchain](https://github.com/dyne/musl) through
[dyne/musl-action](https://github.com/dyne/musl-action). The pinned SDK,
v2.11.0, supplies the compilers, FFmpeg 9.1, librsvg, and libmagic for all four
Linux targets. The recipe builds libsixel and packages the SDK's media type
database alongside `si`.

To reproduce the Linux build, install CMake 3.22 or newer, Ninja, make,
pkg-config, Python, Git, and binutils. Export `CC` and `CXX` with the absolute
paths to the SDK compilers. Install QEMU user emulation if you are building
for another architecture.

```sh
bash ci/musl-check.sh "$(mktemp -d)"
```

The [script](ci/musl-check.sh) prints its work directory, installs the viewer
at `stage/bin/si` under that directory, checks that the ELF is statically
linked, and runs the installed media checks.
Set `SI_MUSL_SDK_VERSION` to your SDK's tag to include it in local builds.

## Build and test locally

The viewer uses standard C++ for console output, libmagic to identify files,
FFmpeg for decoding and scaling, and libsixel to write SIXEL. Use CMake 3.20 or newer and a C++20
compiler. Use an FFmpeg build that can decode GIFs and SVGs. The recipes
build [libsixel 1.8.7-r2](https://github.com/saitoha/libsixel/tree/72ed7d6b4a2252a6245567908c32c4e8e8c226ea).

If pkg-config already finds FFmpeg, libsixel, and libmagic, run these commands from the
project root. For SDKs installed in custom locations, add
`-DFFmpeg_ROOT=/path/to/ffmpeg`, `-DLibSixel_ROOT=/path/to/libsixel`, or
`-DLibMagic_ROOT=/path/to/libmagic` to the configure command. If the database
is in a separate location, set `-DLibMagic_DATABASE=/path/to/magic.mgc` to
the file supplied with the same libmagic version.

Local builds take their version from the latest reachable release tag and
use `v0.0.0` when building without a tag. Pass
`-DSI_BUILD_VERSION=vN.N.N` to set it explicitly. Release CI passes the
selected tag to every build and records the Dyne musl SDK tag in Linux
packages.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure --no-tests=error
cmake --install build --config Release --prefix stage
```

The [native build recipe](ci/native-check.sh) installs into a temporary
`stage` directory, runs CTest, and checks the installed executable with media
fixtures. GitHub runs it on Apple silicon macOS for pull requests.
[Pull request workflow](.github/workflows/native.yml)

GitHub Actions keeps a separate ccache for each build target. The macOS
release and pull request jobs use the same cache key prefix. The local build
recipes also use ccache when it is on your `PATH`.

<details>
<summary>Native build commands by platform</summary>

**Debian 13.** The distro FFmpeg packages include SVG support through librsvg.

```sh
sudo apt-get update
sudo apt-get install build-essential ca-certificates cmake git \
  libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libmagic-dev \
  ninja-build pkgconf python3
bash ci/native-check.sh linux "$(mktemp -d)"
```

**Apple silicon macOS.** Install the Xcode command-line tools first. The
recipe builds shared FFmpeg 7.1.5 with Homebrew's librsvg and JPEG XL libraries.

```sh
brew install cmake jpeg-xl libmagic librsvg ninja pkgconf python
bash ci/native-check.sh macos "$(mktemp -d)"
```

**Windows.** Open an MSYS2 UCRT64 shell and update it with `pacman -Syu`.
The recipe uses the UCRT64 FFmpeg package. [MSYS2 environments](https://www.msys2.org/docs/environments/)

```sh
pacman -S --needed git make mingw-w64-ucrt-x86_64-{cmake,ffmpeg,file,gcc,ninja,pkgconf,python}
bash ci/native-check.sh windows "$(mktemp -d)"
```

To run a native build again from the work directory printed by the recipe,
include its SDK libraries in the loader path. On Linux, add `libsixel-sdk/lib`
to `LD_LIBRARY_PATH`. On macOS, add `ffmpeg-sdk/lib` and `libsixel-sdk/lib`
to `DYLD_LIBRARY_PATH`. On Windows, add `libsixel-sdk/bin` and the MSYS2
`ucrt64/bin` directory to `PATH`.

</details>

### Check rendering in a terminal

Try a wide photo, `tests/fixtures/two-colors.svg`, and a folder with several
images. The output should stay above the prompt. Play
`tests/fixtures/resize-motion.gif`, resize the window while it plays, and make
sure the shell is usable when it finishes. Repeat with a video and Ctrl+C.

On a Linux desktop with a SIXEL-enabled build of xterm, open a VT340 window:

```sh
xterm -xrm '*decTerminalID: vt340'
```

Run `si` in the new window, or start your SSH session there to view remote files.
On macOS, use a SIXEL-capable iTerm2 profile. On Windows, run `si.exe` from a
SIXEL-capable Windows Terminal profile.

## How releases are published

GitHub Actions tags the tested commit on `main` and publishes the archives
after all six builds and installed-media checks pass. Versioning follows
conventional commits through the IETF Tools SemVer action.
[Release workflow](.github/workflows/release.yml)

## Work on the website

From `docs/`, use Node 24 and run `npm ci`, then `npm run dev`. For a production preview, run `npm run build` followed by `npm run preview` and open the printed URL under `/sixel-viz/`. The site pins the Dyne Vite theme to a Git commit.

The [Pages workflow](.github/workflows/pages.yml) builds website changes on pull requests and publishes changes merged or pushed to `main`. You can also run it manually from `main`.
