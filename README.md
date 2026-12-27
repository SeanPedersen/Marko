# <img src="packaging/marko.svg" width="40" alt=""> marko

A small, low-memory Markdown, text and YAML editor for Linux (Wayland), Windows and macOS, for single files and whole folders of notes.

![marko](marko.png)

- **About 14 MB of RAM** on Linux with a typical document open, for reading and editing alike
- One executable of 2.2 MB on Linux, somewhat larger on Windows, with no GPU code, toolkit or bundled libraries
- Edits formatted text in place and changes only the bytes you touch; the rest of the file stays exactly as it was
- Tables, task lists, coloured code, PNG/JPEG/SVG images, outline, find and replace, five themes, live reload
- LaTeX formulas between `$…$` and `$$…$$`, set like KaTeX does: click one to edit its source. With matrices and aligned equations, labelled arrows and braces, colours and boxes, and chemistry (`\ce`, `\pu`); what is not known stays as typed
- Kanban boards in plain Markdown files, compatible with the Obsidian Kanban plugin and Marko
- Folder sidebar with search, tabs, and git status, commit (and push) and revert for single files

marko talks to each system directly: the Wayland protocol on Linux, Win32 on Windows, AppKit on macOS. It draws on the CPU and memory-maps the fonts already on your system.

**State of the ports:** Linux is what marko is developed on. The Windows version has been tested under Wine, not yet on Windows itself. The macOS version runs, but has had little testing so far.

## Build

### Linux

marko is C++23 and on Linux is built with [ftlc](https://github.com/rysana-os/ftlc), which compiles the whole project in about a second.

1. Install ftlc (it goes to `~/.ftlc`):

```
curl -fsSL https://ftlc.sh | bash
```

2. Build and run:

       ./build.sh
       ./marko README.md

`build.sh` finds ftlc on your `PATH` or in `~/.ftlc/bin`; set `FTLC=/path/to/ftlc` to use another one. Extra arguments are passed on, for example `./build.sh -O0 -g`.

ftlc links static executables only and cannot use prebuilt libraries. That is why everything marko needs is in this repository as source.

**Requirements:** x86-64 Linux, a Wayland compositor, and a common font family (Noto Sans, DejaVu or Liberation; Noto Sans CJK for Chinese, Japanese and Korean).

### Windows

Windows 10 (1903) or later. Install a MinGW-w64 GCC 15 or later, open a new PowerShell, and build:

    winget install BrechtSanders.WinLibs.POSIX.UCRT
    powershell -ExecutionPolicy Bypass -File build-windows.ps1

This makes `marko.exe`, which needs no other files. `-Install` after the script's name also copies it to your programs and adds it to the start menu.

`./build-windows.sh` does the same in an MSYS2 UCRT64 shell, or on Linux with a MinGW-w64 cross-compiler (Fedora: `ucrt64-gcc-c++`). `CROSS=x86_64-w64-mingw32-` picks another compiler prefix.

### macOS

macOS 13 or later, with Apple's command line tools 16.3 or later (`xcode-select --install`):

    ./build-macos.sh --install      # makes build/marko.app and copies it to /Applications

`UNIVERSAL=1` builds for Intel and Apple silicon. The app is only signed for your own Mac unless `SIGN` names a Developer ID.

## Install on Linux

    ./install.sh               # builds, then installs to ~/.local with icon and menu entry
    ./install.sh --uninstall

For all users: `./build.sh && sudo PREFIX=/usr/local ./install.sh`.
To open Markdown files with marko by default: `xdg-mime default marko.desktop text/markdown`

## Use

    marko           # continue with the last folder and tabs, or start at the home page
    marko FOLDER    # show a folder in the sidebar
    marko FILE      # open a file in a new tab; a name that does not exist yet starts an empty document

The command returns at once, and marko keeps running without the terminal. While it is running, files and folders open in its window, which comes to the front if the desktop allows it. `marko --foreground` keeps the terminal until the window is closed.

On a Mac, this makes the command available in the terminal:

    sudo ln -s /Applications/marko.app/Contents/MacOS/marko /usr/local/bin/marko

Tabs, folder, scroll positions, settings and the size of the window are kept in `~/.local/state/marko/session` (Windows: `%LOCALAPPDATA%\marko`, macOS: `~/Library/Application Support/marko`). A file named on the command line is added to the saved tabs.

Files open ready to edit; there is no separate reading mode. Changes are **saved automatically** 1.5 seconds after the last one and when the window loses focus.
marko asks before discarding changes, or when another program has changed the file. A file deleted elsewhere is only written again if you say so.

- **Sidebar:** click opens a file in the current tab, middle click in a new one. The pin on a row keeps it at the top of its folder. Right click for new file, pin, cut, copy, paste, copy path and trash. Drag its edge to resize it.
- **File types:** Markdown is formatted; text, YAML, JSON, TOML, HTML, Mermaid and common programming languages are shown as source, with colours. HTML and Mermaid are not rendered. Other text files open from the command line.
- **Links:** a click opens them, a middle click or Ctrl+click in a new tab. This includes `[[Note]]` and `[[Note|label]]`, found anywhere in the folder. Typing `[[` lists the notes in it: the arrow keys choose, Enter or Tab takes one, Escape closes the list. A link to a note that does not exist offers to create it. Paths such as `/images/a.png`, for links and pictures alike, are looked up in the folder of the file and then in each one above it. To edit a link's text, select it with the mouse or use the arrow keys; right click or Ctrl+K changes its address.
- **Formatting row:** the *Aa* button shows it. Its buttons are lit when the row at the caret is a heading, list item, task, quote or code block, and switch that on and off. With several rows selected they change all of them.
- **Selecting:** a double click selects a word, a triple click the whole paragraph, list item, table cell or line of code. Dragging after that adds whole words or lines. The mouse works the same way in one-line fields, such as the search or a file name.
- **Text menu:** right click selected text to format it, make it a link, cut, copy, paste or search the folder for it. Lit buttons show the formatting it has; a click removes it. An address on the clipboard is filled in for new links; pasting one over selected text links that text directly.
- **Tabs:** drag to reorder, double click to rename the file, middle click to close, right click for more.
- **Search:** Ctrl+Shift+F finds file names and text in the whole folder, except in hidden folders and those named `node_modules`, `dist`, `build`, `target` or `venv`.
- **Git:** changed files are coloured and marked in the sidebar. The buttons above the text commit, commit and push, or revert the open file. For a branch with a remote, the bottom of the sidebar shows how many commits it is ahead and behind, as of the last fetch, *Pull* gets the new ones, and *Push* sends all commits that are not on the remote yet. Nothing is merged: if there are new commits on both sides, that is left to git.
- **Print:** the printer button or Ctrl+P opens the desktop's print dialog, which can also save a PDF. Paper always gets dark text on white. Without a print dialog (it needs `xdg-desktop-portal`), your PDF viewer opens instead, as it always does on Windows.
- **Boards:** a file with `kanban-plugin: board` or `marko-kanban-plugin: board` in its front matter opens as a board; see below.

On a Mac, use Command for Ctrl. Different there: Command+Option+F replaces, Command+[ and ] go back and forward, Control+Tab is the next tab, Control+Option+arrows change tables, and Command or Option with the arrow keys move by lines or words as usual.

| Key | Action |
|---|---|
| Ctrl+S | save |
| Ctrl+Z, Ctrl+Y | undo, redo |
| Ctrl+F, Ctrl+H | find, replace; Enter / Shift+Enter / F3 step, Tab switches fields |
| Ctrl+Shift+B / I / K / X | bold, italic, code, strikethrough |
| Ctrl+K | add or edit a link; an empty address removes it |
| Tab, Shift+Tab | indent list item, next / previous table cell |
| Alt+arrows, with Shift | in a table: add, delete rows and columns |
| Ctrl+O, Ctrl+Shift+O, Ctrl+N | open file, open folder, new file |
| Ctrl+W, Ctrl+Shift+T, Ctrl+Tab | close tab, reopen it, next tab |
| Alt+Left / Right | back, forward (outside tables) |
| Ctrl+Shift+F | search the folder |
| Ctrl+D, Ctrl+T | sidebar, outline |
| Ctrl + / - / 0, Ctrl+, | zoom, settings |
| Ctrl+A / C / X / V | select all, copy, cut, paste; also Ctrl+Insert, Shift+Delete, Shift+Insert |
| Ctrl+Left / Right, Ctrl+Up / Down | move by words, by paragraphs; with Shift they select |
| Ctrl+Backspace, Ctrl+Delete | delete a word |
| Ctrl+P | print, or save as PDF |
| Ctrl+R, Ctrl+Q | reload, quit |

Markdown typed by hand works too: `# `, `- `, `1. `, `> `, `- [ ] `, `**bold**`, three backticks and Enter.

## Kanban boards

*New board* on the home page, or *New board here* in a folder's menu, creates one. The *Text* button above a board shows the file itself.

- Click a card to edit it, Ctrl+Enter or a click elsewhere keeps the change, Escape drops it. Drag cards to move them.
- *Open details* on a card (or a click on its preview) opens a window with its title and any amount of Markdown.
- Links in cards work as in text. While a card is being edited in its place, they need Ctrl+click.
- Ctrl+Z works on the whole board. Shift+wheel scrolls sideways.

Obsidian boards stay in Obsidian's format, including parts marko does not show, such as the archive.
Only when a card gets details is the file converted to Marko's format, which has a place for them; **Obsidian then no longer shows it as a board**.

## Limits

- No input methods (Chinese, Japanese or Korean typing), text inside SVG, WebP, remote images, complex scripts (Arabic, Indic) or drag and drop
- Colour emoji on macOS only; those made of several, such as flags, families and skin tones, show as their parts
- On Linux, Wayland only
- Git needs the `git` command; merging is left to it, and so is setting up where a branch is pushed to
- Files that are not UTF-8 or UTF-16, or that mix line endings, open read-only, because saving could damage them

## Code

| Files in `src/` | Purpose |
|---|---|
| `main` | command line, event loop |
| `app`, `app_*` | state and timers; input, editing, find, tabs, folder, menus, the text menu and links, background jobs |
| `view`, `view_*`, `icons` | drawing a frame: document, bars, sidebar, outline and home page, dialogs |
| `kanban`, `wiki_link`, `note_suggestions` | reading and editing boards as text, finding linked notes, suggesting them |
| `app_suggestions` | the list of notes while a link is typed |
| `app_board`, `view_board`, `board_view` | the board in the window |
| `tabs`, `text_field`, `picker` | open files, one-line input, choosing files and folders |
| `file_tree`, `folder_search`, `file_ops` | the sidebar's rows, searching a folder, creating, moving and trashing files |
| `session`, `git` | what is remembered, reading git's output |
| `app_print`, `print_layout` | splitting a document into pages and printing them |
| `pdf`, `deflate` | writing PDF files |
| `document`, `markdown`, `highlight` | parse a file into flat arrays |
| `layout` | line breaking and positions |
| `math`, `math_*` | LaTeX formulas (shown as written while the caret is in them): reading, placing by TeX's rules, brackets of any height, matrices, arrows and boxes, symbols and fonts |
| `chemistry`, `chemistry_tables`, `pattern` | `\ce` and `\pu`: the state machines of mhchem, which write LaTeX, and a small pattern matcher for them |
| `editor`, `source_edit`, `row_style`, `line_prefix` | open file, caret and undo; the pure editing rules, for text and for whole rows |
| `file_store`, `paths`, `text` | atomic saving, paths on every system, encodings |
| `canvas`, `font`, `picture_glyphs`, `images`, `theme` | pixels, glyph cache, emoji, pictures, colours |
| `keys` | the keys marko knows, and what they are called |
| `platform/*.h` | everything that differs between systems: window, handing files to a running marko (`launch`), files, watching, programs, print dialog, fonts |
| `platform/linux`, `windows`, `macos` | one implementation for each system; `platform/posix` is shared by Linux and macOS |

**How editing works:** the file's text is the only model. The parser records which source bytes every rendered character came from (`Document::map`).
`source_edit` turns an action into a small change of those bytes, and the result is parsed again.

## Tests

    tests/run_all.sh

This covers keyboard layouts, folders, sessions and git output, the editing rules (including random edits that must undo cleanly), formulas (against KaTeX's measurements) and chemistry (against mhchem's output), both board formats, printing, starting from a terminal, and real windows in a private, headless `labwc` session.
The window tests need `labwc`, `xkbcli`, `wl-clipboard`, `git` and `python3`, and never touch your own session or trash.

The Windows version is tested on Linux with Wine, after `./build-windows.sh` and with `WINEPREFIX` set: `tests/windows_test.sh` checks files, programs and paths, `tests/windows_window_test.sh` the window and `tests/windows_launch_test.sh` calls from a terminal, both on a private X display (they need `Xvfb`, `openbox`, `xdotool`, `xclip` and ImageMagick).

To draw one frame without a window: `./marko --snapshot out.ppm 1040 760 0 0 README.md`

## Credits

- [MD4C](https://github.com/mity/md4c) (MIT), [stb_truetype and stb_image](https://github.com/nothings/stb) (MIT or public domain) and [NanoSVG](https://github.com/memononen/nanosvg) (zlib), bundled in `third_party/`. MD4C has a small change: dollar signs inside `$$…$$` do not end the formula
- Formulas follow [KaTeX](https://github.com/KaTeX/KaTeX) (MIT) and use its fonts (SIL Open Font License); `src/math_tables.cpp` is made from its sources by `third_party/katex/make_tables.mjs`
- Chemistry is a port of [mhchem](https://github.com/mhchem/MathJax-mhchem) (Apache License 2.0), see `third_party/mhchem`

## License

[MIT](LICENSE). The libraries in `third_party/` keep their own licences.
