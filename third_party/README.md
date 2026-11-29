# Bundled dependencies

The interactive gallery builds these unmodified single-header libraries so
source and release builds can configure without fetching dependencies.

- [Clay](https://github.com/nicbarker/clay/tree/e6cc36941ab2af5d81107617039d6f527a1c660b), [zlib license](clay/LICENSE.md).
- [termbox2](https://github.com/termbox/termbox2/tree/3a955d360f13f53a6c549d3a3ca3109fc9e8ae7f), [MIT license](termbox2/LICENSE).

Release bundles also carry the database from the libmagic SDK used at build
time. [libmagic](https://github.com/file/file) · [License](libmagic/COPYING)
