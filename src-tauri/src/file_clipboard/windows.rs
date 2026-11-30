//! Win32 clipboard: `CF_HDROP` file list plus the shell's "Preferred DropEffect"
//! flag, which Explorer uses to distinguish cut from copy.

use std::path::PathBuf;

use clipboard_win::{raw, Clipboard};

use super::FileClipboard;
use crate::file_ops::TransferMode;

const OPEN_ATTEMPTS: usize = 10;
const DROP_EFFECT_FORMAT: &str = "Preferred DropEffect";
const DROPEFFECT_COPY: u32 = 1;
const DROPEFFECT_MOVE: u32 = 2;

fn drop_effect_format() -> Option<u32> {
    raw::register_format(DROP_EFFECT_FORMAT).map(|format| format.get())
}

pub fn write(paths: &[PathBuf], mode: TransferMode) -> Result<(), String> {
    let _clipboard = Clipboard::new_attempts(OPEN_ATTEMPTS).map_err(|e| e.to_string())?;
    raw::empty().map_err(|e| e.to_string())?;

    let path_strings: Vec<String> = paths.iter().map(|path| path.to_string_lossy().into_owned()).collect();
    raw::set_file_list(&path_strings).map_err(|e| e.to_string())?;

    let effect = if mode == TransferMode::Move { DROPEFFECT_MOVE } else { DROPEFFECT_COPY };
    let format = drop_effect_format().ok_or("Failed to register drop effect format")?;
    raw::set_without_clear(format, &effect.to_le_bytes()).map_err(|e| e.to_string())
}

fn read_drop_effect() -> u32 {
    let Some(format) = drop_effect_format() else { return DROPEFFECT_COPY };
    let mut bytes = Vec::new();
    if raw::get_vec(format, &mut bytes).is_err() || bytes.len() < 4 {
        return DROPEFFECT_COPY;
    }
    u32::from_le_bytes([bytes[0], bytes[1], bytes[2], bytes[3]])
}

pub fn read() -> Option<FileClipboard> {
    let _clipboard = Clipboard::new_attempts(OPEN_ATTEMPTS).ok()?;
    let mut paths = Vec::new();
    raw::get_file_list_path(&mut paths).ok()?;
    let mode = if read_drop_effect() & DROPEFFECT_MOVE != 0 {
        TransferMode::Move
    } else {
        TransferMode::Copy
    };
    Some(FileClipboard { paths, mode })
}

pub fn clear() {
    if let Ok(_clipboard) = Clipboard::new_attempts(OPEN_ATTEMPTS) {
        let _ = raw::empty();
    }
}
