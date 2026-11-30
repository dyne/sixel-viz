# Terminal and output

## Use xterm on Linux

On your local Linux desktop, start a SIXEL-enabled build of xterm in VT340 mode:

```sh
xterm -xrm '*decTerminalID: vt340'
```

In the new window, run `si photo.jpg` to view a local file, or start your SSH session there to view files on another machine.

## View files over SSH

Open a SIXEL-capable terminal on your computer and log in to the remote machine as usual:

```sh
ssh user@server
```

At the remote shell prompt, give `si` a file or folder on that machine:

```sh
si photos/
```

The remote machine reads the files and sends SIXEL graphics back through the SSH session. Your local terminal draws them. This works on a headless server with an ordinary SSH login. To run it directly from your local shell, use `ssh -t user@server 'si photos/'` so `si` gets a terminal and can fit the previews to its width.

## If the image doesn't appear

Before drawing, `si` asks your terminal whether it supports SIXEL. If it reports “this terminal does not advertise SIXEL support”, check whether your terminal emulator supports SIXEL and whether graphics are enabled.

“Could not confirm SIXEL support” means `si` didn't receive a usable reply in time. Both messages stop the command before it sends an image. If you know this terminal can draw SIXEL, you can skip the check for one command:

```sh
si --force-sixel photo.jpg
```

Images, video frames and output rasters have a limit of 64 million pixels each. For a larger image, resize it before running `si`. A smaller terminal window still requires `si` to decode the source frame.

If `si` reports a media error, check the filename and try a known image. A file containing only audio has no video frame to display.

## Adjust the image size

`si` uses the terminal's pixel dimensions when available and leaves space for the shell prompt. If it has only row and column counts, it estimates each character cell at 8 × 16 pixels. To change that estimate for a run in a POSIX shell:

```sh
SI_CELL_SIZE=10x20 si photo.jpg
```

Use whole pixel values in `WIDTHxHEIGHT` form. If the terminal already reports its pixel size, changing the estimate will have no visible effect.

## Save a SIXEL stream

In a POSIX shell, redirect standard output to a file.

```sh
si photo.jpg > photo.six
cat photo.six
```

Redirection to a file or pipe skips the capability check. The first command saves the SIXEL stream with its caption. The second sends it to the current terminal for display. The startup banner and errors go to standard error.

A redirected still keeps its native display size. For video, `si` writes every frame without playback delays. A redirected batch uses rows in an estimated 80-column grid and includes the full caption paths.

## Exit status

| Status | Meaning |
| --- | --- |
| 0 | The command completed, or you quit playback with `q` or `Esc`. |
| 1 | The terminal check failed, or a media or output error occurred. Read the message on standard error. |
| 2 | The command line was invalid. Run `si --help` to check the syntax. |
| 130 | Ctrl+C interrupted playback. |
