# View photos and video

## Browse a folder

```sh
si wildlife/
```

A folder produces a contact sheet, oldest files first. Allow 40 terminal character cells per preview column. An 80-cell terminal fits two columns, a 120-cell terminal fits three, and a narrower window can show one. `si` reads one directory level. It places each new preview in the column with the most space below its last item. If you resize the window while the folder is being drawn, the remaining previews use the new width.

When the terminal reports pixel dimensions, the caption sits on the first text row below the preview. If only rows and columns are available, the caption sits immediately above the preview. It gives its capture date (or modification date when there is no capture date), size and path relative to your current directory. Sizes use B, K, M and G in steps of 1024. When the full caption would overflow the column, `si` shows the filename on its own. A trailing `~` means the filename itself was shortened.

A play symbol marks videos in the sheet. The preview comes from about a tenth of the way through the clip, or from the first frame if timing or seeking is unavailable.
The line immediately below a video’s caption shows its frame dimensions and duration in the form `size 1920 x 1080 - length 00:02:34`.

`si` identifies files by their contents. It skips unsupported files when browsing a folder or expanding a pattern. If you pass an unsupported file directly, `si` reports its detected type.

## Browse and select interactively

~~~sh
si -i wildlife/
~~~

On Linux and macOS, the interactive gallery stays open while you browse. Move with the arrows or `h`/`j`/`k`/`l`. Toggle a selection with Enter, Space, or by clicking its thumbnail. Scroll by wheel, drag, or Page Up/Down. Tap and swipe work when your terminal forwards touch as mouse events.

Press `-` for smaller thumbnails or `+` for larger ones. The grid reflows and keeps the focused item in view.

Press `p` or `s` to view the focused item at full terminal size. Still images stay open until Esc or `q`. Videos and animated images play once, silently, and then return to the gallery. Esc and `q` also stop playback and return to the gallery.

From the gallery, press Esc or `q` to return to the shell and print the selection on one line. Each path is relative to your working directory and quoted for pasting into Bash or Zsh. Use `si -i wildlife/ > selection.txt` to save just that line.

## Open one file

```sh
si wildlife/egret.jpg
si wildlife/snake.mp4
```

A photo fits the terminal window. A video or animated GIF plays once, silently. Resize the window during playback to refit the picture. Press `q` or `Esc` to stop playback and return to the shell, including over SSH. Neither key needs Enter. Ctrl+C also interrupts playback.

During video playback, the line below the picture shows elapsed time, total
duration, and a progress bar. Press Left or Right to jump ten seconds.
Holding an arrow increases the jump up to sixty seconds. This also works when
you open a video from the gallery with `p` or `s`. If the video has no known
duration, the total is shown as `--:--:--`.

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
