# View photos and video

## Browse a folder

```sh
si wildlife/
```

A folder produces a two-column contact sheet, oldest files first. `si` reads one directory level. It places each new preview in the column with more space below the last item.

The caption below each preview gives its capture date (or modification date when there is no capture date), size and path relative to your current directory. Sizes use B, K, M and G in steps of 1024. A narrow column can shorten the caption.

A play symbol marks videos in the sheet. The preview comes from about a tenth of the way through the clip, or from the first frame if timing or seeking is unavailable.

## Open one file

```sh
si wildlife/egret.jpg
si wildlife/snake.mp4
```

A photo fits the terminal window. A video or animated GIF plays once, silently. Resize the window during playback to refit the picture. Let the clip finish or press Ctrl+C to return to the shell.

## Select some files

```sh
si 'wildlife/*.jpg'
si 'first photo.jpg' 'second photo.jpg'
si -- -scan.jpg
```

Quote a pattern to let `si` expand it. Patterns accept `*`, `?` and bracket sets or ranges such as `[0-9]`. Quote filenames containing spaces. Use `--` before any filename that begins with a hyphen.

## Check the installed version

```sh
si --help
si --version
```

Help lists the accepted inputs and examples. The version report includes the build version and component information for FFmpeg, libsixel and the Dyne musl SDK.
