# Marko

A simple, lightweight WYSIWYG Markdown editor for Linux (Wayland), Windows and macOS.

![Marko](marko.png)

## Features

- WYSIWYG Markdown inline editor
- Lightweight native UI: ca. 16 MB of RAM, 2 MB executable
- LaTeX formulas, tables and highlighted code
- Open, view and search folders (dir tree in sidebar)
- Obsidian Kanban plugin support
- Obsidian like file linking syntax: [[file_name]]
- Basic git integration (commit, revert, pull+push)
- Marks for what changed since the last commit, beside the text and the scrollbar (solid: added, dashed: edited, arrow: deleted); click one (or press Alt+F3) to see and revert it
- Tabbed interface
- CLI support: `marko .` or `marko file.`
- Free and open-source. No telemetry or bloat.

## Changelog

See [CHANGELOG.md](CHANGELOG.md)

## Installation from source

Clone the repository, then:

- Linux: install [ftlc](https://github.com/rysana-os/ftlc) and run `./install.sh`
- macOS: run `./build-macos.sh --install`
- Windows: install MinGW-w64 (GCC 15+) and run `powershell -ExecutionPolicy Bypass -File build-windows.ps1 -Install`

To open `.md` files with Marko by default, right click one, select "Open with" and choose Marko.

## References

Design is inspired by: [MarkPad](https://github.com/alecdotdev/Markpad) by Alec Ames

Bundled libraries and their licenses are in [third_party](third_party).

Similar projects:
- <https://github.com/ajkdrag/otterly>
- <https://github.com/Keshav-writes-code/Cherit>
