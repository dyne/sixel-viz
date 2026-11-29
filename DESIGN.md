---
name: sixel-viz
description: A terminal media viewer shown through its own SIXEL output in the Dyne Vite theme.
colors:
  paper: "#ffeedd"
  ink: "#251e18"
  accent: "#984817"
  on-accent: "#ffffff"
  console: "#171510"
  command: "#fff0df"
  prompt: "#eab68a"
  caption: "#e4d5c2"
typography:
  display:
    fontFamily: "Syne, sans-serif"
    fontSize: "clamp(2.7rem, 4.6vw, 4.6rem)"
    fontWeight: 700
    lineHeight: 1.02
    letterSpacing: "-0.04em"
rounded:
  panel: "0.75rem"
  pill: "999px"
components:
  install:
    backgroundColor: "{colors.accent}"
    textColor: "{colors.on-accent}"
    rounded: "{rounded.pill}"
    padding: "0.7rem 1.35rem"
  terminal:
    backgroundColor: "{colors.console}"
    textColor: "{colors.command}"
    rounded: "{rounded.panel}"
    padding: "clamp(0.85rem, 2vw, 1.6rem)"
---

# sixel-viz

## Overview

The homepage lets a shell user recognise the result of a command before installing `si`. It pairs the command with its real output. The guide continues in the same Dyne typefaces and colours, with the VitePress sidebar and search available throughout the reading pages.

## Colors

Use the theme's semantic colours for the page, navigation and controls so they follow the reader's appearance preference. Its warm orange accent highlights the headline's last phrase and the install link. The terminal example keeps its own dark background in both appearances. Keep the colours produced by `si` in the example images.

## Typography

Syne sets the headline, section headings and guide titles. Inter carries explanations and control labels. JetBrains Mono distinguishes commands, filenames, dates and sizes.

## Layout

The homepage places the headline and install link beside a wider terminal example. The guide index uses a narrower heading column and a wider list of links, separated by fine rules. Both layouts stack at 800px. At 360px and below, the output selector moves below the figure label.

## Components

The example opens on the folder output. Its two labelled buttons switch the command, image and captions together. The pressed button uses the page's text colour as its fill.

The install link uses Dyne's filled pill button. Each guide entry puts its title and a one-line description inside a single link. Documentation pages retain the theme's local search, table of contents and appearance control.
