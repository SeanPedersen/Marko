# Releases

## Unreleased

- Replaced the Tauri/Svelte app with a native C++23 editor for Linux (Wayland), Windows and macOS
- Changes since the last commit are marked beside the text and along the scrollbar, and can be shown and reverted one by one (Alt+F3, Shift+Alt+F3)
- The git state in the sidebar follows commits and other changes made by other programs, also in closed folders
- Settings start fresh: they are now kept in `~/.local/state/marko` (Windows: `%LOCALAPPDATA%\marko`, macOS: `~/Library/Application Support/marko`)
- Colour emoji on Linux need Noto Color Emoji (`noto-fonts-emoji`)
- HTML and Mermaid files are shown as source, no longer rendered
- License changed from BSD 3-Clause to MIT

## 4.20

- Rename to Marko
- Support folder opening (view file tree)
- Replaced Monaco editor with Milkdown WYSIWYG Markdown editor
  - Unified editing and viewing in a single WYSIWYG interface
- Removed Vim mode
- Simplified UI by removing edit/view toggle and split controls
- Add Obsidian style file linking

## v2.4.3
- Added Vim mode
- Added theme toggle
- Fixed titlebar icon color
- Added togglable status bar
- Added optional word count in status bar
- Added Obsidian `![[]]` embed support

## v2.4.2
- Added full width toggle

## v2.4.1
- Added Mermaid diagram support
- Security fixes

## v2.4.0
- Added split view
- Added scroll sync between editor and viewer

## v2.3.6
- Fixed zoom handling in editor
- Added ARM64 support

## v2.3.5
- Fixed window positioning and sizing
- Fixed light mode startup and editor theme
- Added Command Palette additional features and keybinds
	- Bold `Ctrl/Cmd + B`
	- Italic `Ctrl/Cmd + I`
	- Underline `Ctrl/Cmd + U`
	- Insert Table
	- Toggle Minimap
	- Toggle Word Wrap
	- Toggle Line Numbers

## v2.3.3
- Added window position memory
- Added window size memory

## v2.3.1
- Fixed tab rearranging on all platforms
- Added portable mode

## v2.3.0
- Added macOS and Linux support (preview)
- Added support for common text files

## v2.2.1
- Renamed to **Markpad** (formerly **Markdown Viewer**)
- Added zoom (`Ctrl/Cmd + Mouse Wheel`/`Ctrl/Cmd + +`/`Ctrl/Cmd + -`/`Ctrl/Cmd + 0`) in viewer and editor
- Fixed titlebar dragging
- Added `Ctrl/Cmd + E` for toggling between viewer and editor

## v2.2.0
- Integrated [Monaco](https://github.com/microsoft/monaco-editor) for embedded text editing
- Added tabs
- Added native context menus
- Improved drag-and-drop support

## v2.1.1
- Added tabs (alpha)
- Updated app and file icon

## v2.1.0
- Integrated custom installer into main executable
- Added .md file association on installation
- Added syntax highlighting
- Added LaTeX formatting
