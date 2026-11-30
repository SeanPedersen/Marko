//! NSPasteboard file URLs. macOS has no cut flag on the pasteboard (Finder moves
//! via ⌘⌥V instead), so a cut is remembered by the pasteboard change count:
//! it stays a move only while nobody else has written to the pasteboard since.

use std::path::PathBuf;
use std::sync::Mutex;

use objc2::rc::Retained;
use objc2::runtime::ProtocolObject;
use objc2_app_kit::{NSPasteboard, NSPasteboardTypeFileURL, NSPasteboardWriting};
use objc2_foundation::{NSArray, NSInteger, NSString, NSURL};

use super::FileClipboard;
use crate::file_ops::TransferMode;

static CUT_CHANGE_COUNT: Mutex<Option<NSInteger>> = Mutex::new(None);

pub fn write(paths: &[PathBuf], mode: TransferMode) -> Result<(), String> {
    let pasteboard = NSPasteboard::generalPasteboard();
    pasteboard.clearContents();

    let urls: Vec<Retained<ProtocolObject<dyn NSPasteboardWriting>>> = paths
        .iter()
        .map(|path| {
            let url = NSURL::fileURLWithPath(&NSString::from_str(&path.to_string_lossy()));
            ProtocolObject::from_retained(url)
        })
        .collect();
    if !pasteboard.writeObjects(&NSArray::from_retained_slice(&urls)) {
        return Err("Failed to write to pasteboard".to_string());
    }

    *CUT_CHANGE_COUNT.lock().unwrap() =
        (mode == TransferMode::Move).then(|| pasteboard.changeCount());
    Ok(())
}

pub fn read() -> Option<FileClipboard> {
    let pasteboard = NSPasteboard::generalPasteboard();
    let items = pasteboard.pasteboardItems()?;
    let file_url_type = unsafe { NSPasteboardTypeFileURL };

    let paths = items
        .iter()
        .filter_map(|item| item.stringForType(file_url_type))
        .filter_map(|url_string| NSURL::URLWithString(&url_string))
        .filter_map(|url| url.path())
        .map(|path| PathBuf::from(path.to_string()))
        .collect();

    let is_cut = *CUT_CHANGE_COUNT.lock().unwrap() == Some(pasteboard.changeCount());
    let mode = if is_cut { TransferMode::Move } else { TransferMode::Copy };
    Some(FileClipboard { paths, mode })
}

pub fn clear() {
    NSPasteboard::generalPasteboard().clearContents();
    *CUT_CHANGE_COUNT.lock().unwrap() = None;
}
