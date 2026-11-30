# Install and get started

Install `si` on the machine that holds your photos and videos. If you connect over SSH, log in first and use the installation instructions for the **remote machine's operating system**. On your own computer, the only display requirement is a terminal with SIXEL support. [View files over SSH](./terminal#view-files-over-ssh)

## Apple silicon macOS

In Terminal, run this command to install or update `si` and use it immediately:

```sh
curl -fsSL https://dyne.org/sixel-viz/install.sh | bash && export PATH="$HOME/.local/bin:$PATH"
```

With the default zsh shell, the installer adds `~/.local/bin` to your zsh startup file if it is missing from `PATH`. Future terminal windows can then run `si`. The install includes FFmpeg, libsixel and their runtime libraries. No Homebrew or administrator access is needed.

## Linux

```sh
curl -fsSL https://dyne.org/sixel-viz/install.sh | bash
```

Run `~/.local/bin/si` directly or put `~/.local/bin` on your `PATH` to use `si` from any directory.

If you use xterm on your Linux desktop, [open it in VT340 mode](./terminal#use-xterm-on-linux) to display SIXEL images.

On both platforms, `~/.local/bin/si` launches the executable in `~/.local/lib/sixel-viz/current/`. Set `SI_PREFIX` to choose a different install prefix and add its `bin/` directory to your `PATH`.

## Windows x86-64

In PowerShell, download and run the installer:

```powershell
$installer = Join-Path $env:TEMP 'sixel-viz-install.ps1'
Invoke-WebRequest -UseBasicParsing https://dyne.org/sixel-viz/install.ps1 -OutFile $installer
powershell -NoProfile -ExecutionPolicy Bypass -File $installer
```

Run the installed command with `& "$env:LOCALAPPDATA\sixel-viz\current\si.exe" --version`. If you set `SI_PREFIX`, the executable is in its `current\` directory instead.

## Update an existing installation

Rerun the same installer. It checks the downloaded archive against the release's SHA-256 checksum, a fingerprint calculated from the file's contents. A mismatch stops the update and leaves the installed copy in place. After verification, the installer replaces the executable and its bundled libraries. It also removes earlier installations stored in checksum-named directories under the same prefix.

## Open your first photo

From a directory containing a photo, substitute its filename below.

```sh
si photo.jpg
```

The photo appears above your next shell prompt. To see several files side by side, give `si` a folder. [View photos and video](./viewing)

## Install from a release archive

Choose the archive for your OS and processor. Each release includes `SHA256SUMS.txt` for checking the download. [Download a release](https://github.com/dyne/sixel-viz/releases/latest)

| Platform | Available builds | What to keep together |
| --- | --- | --- |
| Linux | x86-64, AArch64, 32-bit ARM hard-float, RISC-V 64-bit | The static `si` binary runs on its own. |
| macOS | Apple silicon | Keep the `lib/` directory beside `si`. |
| Windows | x86-64 | Keep the DLLs beside `si.exe`. |

After extracting, run `./si photo.jpg` on Linux or macOS, or `.\si.exe photo.jpg` in PowerShell.
