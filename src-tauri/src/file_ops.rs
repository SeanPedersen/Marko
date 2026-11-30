//! File tree paste operations: copy or move files/directories into a target
//! directory. Name collisions resolve to "name copy.ext", "name copy 2.ext", …
//! so a paste never overwrites existing data.

use std::fs;
use std::io;
use std::path::{Path, PathBuf};

use serde::Serialize;

const MAX_COPY_SUFFIX: u32 = 10_000;

fn split_name(name: &str, is_dir: bool) -> (&str, &str) {
    if is_dir {
        return (name, "");
    }
    // Leading dot is part of the stem for dotfiles like ".gitignore"
    match name.rfind('.') {
        Some(idx) if idx > 0 => (&name[..idx], &name[idx..]),
        _ => (name, ""),
    }
}

fn unique_destination(target_dir: &Path, name: &str, is_dir: bool) -> io::Result<PathBuf> {
    let direct = target_dir.join(name);
    if !direct.exists() {
        return Ok(direct);
    }
    let (stem, ext) = split_name(name, is_dir);
    for n in 1..=MAX_COPY_SUFFIX {
        let suffix = if n == 1 { " copy".to_string() } else { format!(" copy {n}") };
        let candidate = target_dir.join(format!("{stem}{suffix}{ext}"));
        if !candidate.exists() {
            return Ok(candidate);
        }
    }
    Err(io::Error::new(io::ErrorKind::AlreadyExists, "No free destination name"))
}

fn copy_recursive(source: &Path, dest: &Path) -> io::Result<()> {
    if !source.is_dir() {
        fs::copy(source, dest)?;
        return Ok(());
    }
    fs::create_dir(dest)?;
    for entry in fs::read_dir(source)? {
        let entry = entry?;
        copy_recursive(&entry.path(), &dest.join(entry.file_name()))?;
    }
    Ok(())
}

fn move_path(source: &Path, dest: &Path) -> io::Result<()> {
    if fs::rename(source, dest).is_ok() {
        return Ok(());
    }
    // rename fails across filesystems — fall back to copy + delete
    copy_recursive(source, dest)?;
    if source.is_dir() {
        fs::remove_dir_all(source)
    } else {
        fs::remove_file(source)
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum TransferMode {
    Copy,
    Move,
}

#[derive(Serialize, Clone)]
pub struct PastedEntry {
    pub source: String,
    pub destination: String,
    pub moved: bool,
}

#[derive(Serialize, Clone)]
#[serde(rename_all = "camelCase")]
pub struct PasteReport {
    pub target_dir: String,
    pub pasted: Vec<PastedEntry>,
    pub errors: Vec<String>,
}

/// Copy or move `source` into `target_dir`; returns where the entry ended up.
pub fn paste_into(source: &Path, target_dir: &Path, mode: TransferMode) -> Result<PathBuf, String> {
    if !source.exists() {
        return Err(format!("Source no longer exists: {}", source.display()));
    }
    if !target_dir.is_dir() {
        return Err(format!("Target is not a directory: {}", target_dir.display()));
    }

    let source_canon = source.canonicalize().map_err(|e| e.to_string())?;
    let target_canon = target_dir.canonicalize().map_err(|e| e.to_string())?;
    if source.is_dir() && target_canon.starts_with(&source_canon) {
        return Err(format!("Cannot paste a folder into itself: {}", source.display()));
    }

    let is_move = mode == TransferMode::Move;
    // Moving into the folder it already lives in is a no-op
    if is_move && source_canon.parent() == Some(target_canon.as_path()) {
        return Ok(source.to_path_buf());
    }

    let name = source
        .file_name()
        .ok_or("Source has no file name")?
        .to_string_lossy()
        .into_owned();
    let dest = unique_destination(target_dir, &name, source.is_dir()).map_err(|e| e.to_string())?;

    let result = if is_move { move_path(source, &dest) } else { copy_recursive(source, &dest) };
    result.map_err(|e| e.to_string())?;
    Ok(dest)
}

/// Paste every source into `target_dir`, collecting per-entry failures instead of aborting.
pub fn paste_all(sources: &[PathBuf], target_dir: &Path, mode: TransferMode) -> PasteReport {
    let mut report = PasteReport {
        target_dir: target_dir.to_string_lossy().into_owned(),
        pasted: Vec::with_capacity(sources.len()),
        errors: Vec::new(),
    };
    for source in sources {
        match paste_into(source, target_dir, mode) {
            Ok(dest) => report.pasted.push(PastedEntry {
                source: source.to_string_lossy().into_owned(),
                destination: dest.to_string_lossy().into_owned(),
                moved: mode == TransferMode::Move,
            }),
            Err(error) => report.errors.push(error),
        }
    }
    report
}
