//! OS-level file clipboard, interoperable with the native file manager
//! (Nautilus/Dolphin/…, Windows Explorer, Finder): files cut or copied in
//! Marko can be pasted there and vice versa.
//!
//! All functions must be called on the main (UI) thread — GTK requires it.

use std::path::PathBuf;

use crate::file_ops::TransferMode;

#[cfg(any(
    target_os = "linux",
    target_os = "dragonfly",
    target_os = "freebsd",
    target_os = "netbsd",
    target_os = "openbsd"
))]
#[path = "linux.rs"]
mod platform;

#[cfg(target_os = "windows")]
#[path = "windows.rs"]
mod platform;

#[cfg(target_os = "macos")]
#[path = "macos.rs"]
mod platform;

pub struct FileClipboard {
    pub paths: Vec<PathBuf>,
    pub mode: TransferMode,
}

pub fn write(paths: &[PathBuf], mode: TransferMode) -> Result<(), String> {
    platform::write(paths, mode)
}

/// Files currently on the clipboard, or `None` if it holds no file references.
pub fn read() -> Option<FileClipboard> {
    platform::read().filter(|clipboard| !clipboard.paths.is_empty())
}

pub fn clear() {
    platform::clear();
}

/// Paste the clipboard's files next to / into the right-clicked tree entry:
/// a folder receives them, a file's parent folder does. File I/O runs off the
/// main thread; the result is emitted as `file-tree-pasted`.
pub fn paste_into_entry(app: &tauri::AppHandle, entry: &std::path::Path) {
    use tauri::{Emitter, Manager};

    let Some(clipboard) = read() else { return };
    let target_dir = if entry.is_dir() {
        entry.to_path_buf()
    } else {
        match entry.parent() {
            Some(parent) => parent.to_path_buf(),
            None => return,
        }
    };

    let app = app.clone();
    std::thread::spawn(move || {
        let report = crate::file_ops::paste_all(&clipboard.paths, &target_dir, clipboard.mode);
        // A completed cut is consumed, matching file manager behavior
        if clipboard.mode == TransferMode::Move && report.errors.is_empty() {
            let _ = app.run_on_main_thread(clear);
        }
        if let Some(window) = app.get_webview_window("main") {
            let _ = window.emit("file-tree-pasted", report);
        }
    });
}
