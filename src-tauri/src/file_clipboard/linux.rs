//! GTK clipboard (X11 + Wayland). Offers the GNOME (`x-special/gnome-copied-files`)
//! and freedesktop/KDE (`text/uri-list` + `application/x-kde-cutselection`)
//! formats, plus plain-text paths for pasting into terminals and editors.

use std::path::PathBuf;

use gtk::{gdk, glib, Clipboard, TargetEntry, TargetFlags};

use super::FileClipboard;
use crate::file_ops::TransferMode;

const GNOME_COPIED_FILES: &str = "x-special/gnome-copied-files";
const URI_LIST: &str = "text/uri-list";
const KDE_CUT_SELECTION: &str = "application/x-kde-cutselection";
// Text-only clipboard format some Nautilus versions fall back to
const NAUTILUS_TEXT_HEADER: &str = "x-special/nautilus-clipboard";
const TEXT_TARGETS: [&str; 4] = ["UTF8_STRING", "text/plain;charset=utf-8", "text/plain", "STRING"];

const INFO_GNOME: u32 = 0;
const INFO_URI_LIST: u32 = 1;
const INFO_KDE_CUT: u32 = 2;
const INFO_TEXT: u32 = 3;

fn clipboard() -> Clipboard {
    Clipboard::get(&gdk::SELECTION_CLIPBOARD)
}

fn target(name: &str, info: u32) -> TargetEntry {
    TargetEntry::new(name, TargetFlags::empty(), info)
}

pub fn write(paths: &[PathBuf], mode: TransferMode) -> Result<(), String> {
    let uris = paths
        .iter()
        .map(|path| glib::filename_to_uri(path, None).map(|uri| uri.to_string()))
        .collect::<Result<Vec<_>, _>>()
        .map_err(|e| e.to_string())?;

    let is_move = mode == TransferMode::Move;
    let gnome_payload = format!("{}\n{}", if is_move { "cut" } else { "copy" }, uris.join("\n"));
    let uri_list_payload = format!("{}\r\n", uris.join("\r\n"));
    let kde_cut_payload = if is_move { "1" } else { "0" };
    let text_payload = paths
        .iter()
        .map(|path| path.to_string_lossy())
        .collect::<Vec<_>>()
        .join("\n");

    let mut targets = vec![
        target(GNOME_COPIED_FILES, INFO_GNOME),
        target(URI_LIST, INFO_URI_LIST),
        target(KDE_CUT_SELECTION, INFO_KDE_CUT),
    ];
    targets.extend(TEXT_TARGETS.iter().map(|name| target(name, INFO_TEXT)));

    let clipboard = clipboard();
    let owned = clipboard.set_with_data(&targets, move |_, selection, info| {
        let bytes = match info {
            INFO_GNOME => gnome_payload.as_bytes(),
            INFO_URI_LIST => uri_list_payload.as_bytes(),
            INFO_KDE_CUT => kde_cut_payload.as_bytes(),
            _ => {
                selection.set_text(&text_payload);
                return;
            }
        };
        selection.set(&selection.target(), 8, bytes);
    });
    if !owned {
        return Err("Failed to take clipboard ownership".to_string());
    }
    // Hand the data to the clipboard manager so it survives Marko quitting
    clipboard.store();
    Ok(())
}

fn read_target(clipboard: &Clipboard, name: &str) -> Option<String> {
    let selection = clipboard.wait_for_contents(&gdk::Atom::intern(name))?;
    let data = selection.data();
    if data.is_empty() {
        return None;
    }
    String::from_utf8(data).ok()
}

fn parse_uris<'a>(lines: impl Iterator<Item = &'a str>) -> Vec<PathBuf> {
    lines
        .map(str::trim)
        .filter(|line| !line.is_empty() && !line.starts_with('#'))
        .filter_map(|uri| glib::filename_from_uri(uri).ok().map(|(path, _)| path))
        .collect()
}

/// Parses "copy|cut\n<uri>\n<uri>…" (GNOME format, also the Nautilus text fallback body)
fn parse_verb_and_uris(payload: &str) -> Option<FileClipboard> {
    let mut lines = payload.lines();
    let mode = match lines.next()?.trim() {
        "cut" => TransferMode::Move,
        "copy" => TransferMode::Copy,
        _ => return None,
    };
    Some(FileClipboard { paths: parse_uris(lines), mode })
}

pub fn read() -> Option<FileClipboard> {
    let clipboard = clipboard();

    if let Some(payload) = read_target(&clipboard, GNOME_COPIED_FILES) {
        return parse_verb_and_uris(&payload);
    }

    if let Some(payload) = read_target(&clipboard, URI_LIST) {
        let is_cut = read_target(&clipboard, KDE_CUT_SELECTION).is_some_and(|flag| flag.trim() == "1");
        let mode = if is_cut { TransferMode::Move } else { TransferMode::Copy };
        return Some(FileClipboard { paths: parse_uris(payload.lines()), mode });
    }

    let text = clipboard.wait_for_text()?;
    let body = text.strip_prefix(NAUTILUS_TEXT_HEADER)?;
    parse_verb_and_uris(body.trim_start())
}

pub fn clear() {
    // Only the owner can clear; setting empty text takes ownership if another app holds it
    clipboard().set_text("");
}
