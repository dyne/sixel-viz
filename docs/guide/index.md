# Install and get started

The sixel-viz command is called `si`. You need a terminal emulator that can display SIXEL graphics. If you use xterm, choose a build with SIXEL support. Your choice of shell (such as Bash or PowerShell) is independent of the terminal's graphics support.

## Linux and Apple silicon macOS

```sh
curl -fsSL https://raw.githubusercontent.com/dyne/sixel-viz/main/install.sh | bash
```

The installer checks the release archive's SHA-256 and installs under `~/.local` without root access. If your shell cannot find `si`, run `~/.local/bin/si` or add `~/.local/bin` to your `PATH`. Set `SI_PREFIX` to choose another prefix. Run the installer again to update.

## Windows x86-64

In PowerShell, download and run the installer.

```powershell
$installer = Join-Path $env:TEMP 'sixel-viz-install.ps1'
Invoke-WebRequest -UseBasicParsing https://raw.githubusercontent.com/dyne/sixel-viz/main/install.ps1 -OutFile $installer
powershell -NoProfile -ExecutionPolicy Bypass -File $installer
```

It checks the archive's SHA-256 and prints the full path to `si.exe` under `%LOCALAPPDATA%\sixel-viz`. Use that path in PowerShell, for example `& 'full\path\to\si.exe' 'photo.jpg'`.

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
