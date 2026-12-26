# marko

A small, low-memory Markdown, text and YAML reader and editor for Wayland.

- **About 13 MB of RAM** with a typical document open, for reading and editing alike
- One static executable of about 600 KB, with no GPU, toolkit or shared libraries
- Edits formatted text in place and changes only the bytes you touch; the rest of the file stays exactly as it was
- Tables, task lists, coloured code, PNG/JPEG images, outline, find and replace, five themes, live reload

marko speaks the Wayland protocol directly, draws on the CPU into shared memory, and memory-maps the fonts already on your system.

## Build

marko is C++23 and is built with [ftlc](https://github.com/rysana-os/ftlc), which compiles the whole project in about half a second.

1. Install ftlc (it goes to `~/.ftlc`):

       curl -fsSL https://ftlc.sh | bash

2. Build and run:

       ./build.sh
       ./marko README.md

`build.sh` finds ftlc on your `PATH` or in `~/.ftlc/bin`; set `FTLC=/path/to/ftlc` to use another one. Extra arguments are passed on, for example `./build.sh -O0 -g`.
To install, copy the executable: `cp marko ~/.local/bin/`.

ftlc links static executables only and cannot use prebuilt libraries. That is why everything marko needs is in this repository as source.

**Requirements:** x86-64 Linux, a Wayland compositor, and a common font family (Noto Sans, DejaVu or Liberation; Noto Sans CJK for Chinese, Japanese and Korean).

## Use

    marko FILE      # a file name that does not exist yet starts an empty document

Files open for reading. While editing, changes are **saved automatically** 1.5 seconds after the last one and when the window loses focus.
marko asks before discarding changes, or when another program has changed the file.

| Key | Action |
|---|---|
| Ctrl+E, Esc | start, stop editing |
| Ctrl+S | save |
| Ctrl+Z, Ctrl+Y | undo, redo |
| Ctrl+F, Ctrl+H | find, replace; Enter / Shift+Enter / F3 step, Tab switches fields |
| Ctrl+Shift+B / I / K / X | bold, italic, code, strikethrough |
| Tab, Shift+Tab | indent list item, next / previous table cell |
| Alt+arrows, with Shift | in a table: add, delete rows and columns |
| Ctrl+click | follow a link while editing |
| Ctrl+B, Ctrl+T, Ctrl + / - / 0 | outline, theme, zoom |
| Ctrl+A / C / X / V | select all, copy, cut, paste |
| Ctrl+R, Ctrl+Q | reload, quit |

Markdown typed by hand works too: `# `, `- `, `1. `, `> `, `- [ ] `, `**bold**`, three backticks and Enter.

## Limits

- No input methods (Chinese, Japanese or Korean typing), colour emoji, SVG, WebP, remote images, complex scripts (Arabic, Indic) or drag and drop
- Wayland only
- Files that are not UTF-8 or UTF-16, or that mix line endings, open read-only, because saving could damage them

## Code

| Files in `src/` | Purpose |
|---|---|
| `main` | event loop |
| `app`, `app_edit`, `view` | state and input, edit mode, drawing a frame |
| `document`, `markdown`, `highlight` | parse a file into flat arrays |
| `layout` | line breaking and positions |
| `editor`, `source_edit`, `line_prefix` | open file, caret and undo; the pure editing rules |
| `file_store`, `file_watch`, `text` | atomic saving, live reload, encodings |
| `canvas`, `font`, `images`, `theme` | pixels, glyph cache, pictures, colours |
| `wayland`, `keymap` | window, input and clipboard over the raw protocol |

**How editing works:** the file's text is the only model. The parser records which source bytes every rendered character came from (`Document::map`).
`source_edit` turns an action into a small change of those bytes, and the result is parsed again.

## Tests

    tests/run_all.sh

This covers keyboard layouts, the editing rules (including random edits that must undo cleanly), and real windows in a private, headless `labwc` session.
The window tests need `labwc`, `xkbcli` and `python3`.

To draw one frame without a window: `./marko --snapshot out.ppm 1040 760 0 0 README.md`

## Credits

- [MD4C](https://github.com/mity/md4c) (MIT), [stb_truetype and stb_image](https://github.com/nothings/stb) (MIT or public domain), bundled in `third_party/`

## License

[MIT](LICENSE). The libraries in `third_party/` keep their own licences.
