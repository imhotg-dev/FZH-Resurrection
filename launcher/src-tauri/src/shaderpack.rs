//! The shader list (docs/launcher-contract.md, "Shader list"): a recorded pipeline cache without
//! its shader code (the .key and .meta files, an empty profile.bin), bundled with the launcher. In
//! prepare mode (`SHADPS4_PREPARE_SHADERS=1`) the emulator rebuilds every shader it names from the
//! player's own game files and merges the pipelines into this PC's cache, then exits before the
//! game runs. `tools/shader-pack.py` is the reference implementation of the file format.
//!
//! This part knows nothing of Tauri, so a test can drive the whole flow; `shaders.rs` is the state
//! the UI sees and decides when the step runs.

use crate::error::{seconds, Msg};
use crate::game::Owned;
use flate2::{Decompress, FlushDecompress, Status};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::HashSet;
use std::io::{BufRead, BufReader, Read, Write};
use std::path::{Path, PathBuf};
use std::process::Child;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;
use std::time::{Duration, Instant};

const MAGIC: &[u8] = b"FZHSP1\n";
pub const PROFILE: &str = "profile.bin";
const MAX_NAME: usize = 64;
const MAX_ENTRY: u64 = 64 << 20;
const MAX_UNPACKED: u64 = 1 << 30;
/// How long a preparation may take before the emulator is killed.
pub const PREPARE_TIMEOUT: Duration = Duration::from_secs(600);

// ---------- The list file ----------

const RESERVED: &[&str] = &["con", "prn", "aux", "nul"];

fn valid_name(raw: &[u8]) -> Option<&str> {
    let name = std::str::from_utf8(raw).ok()?;
    let (stem, ext) = name.rsplit_once('.')?;
    let stem_ok = !stem.is_empty() && stem.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_');
    let lower = stem.to_ascii_lowercase();
    // Device names that Windows would open instead of a file.
    let device = RESERVED.contains(&lower.as_str())
        || (lower.len() == 4 && (lower.starts_with("com") || lower.starts_with("lpt")) && lower.as_bytes()[3].is_ascii_digit());
    (stem_ok && !device && matches!(ext, "key" | "meta" | "spv" | "bin")).then_some(name)
}

/// Reads exact byte counts from a zlib stream and knows whether the stream ended.
struct Inflater<R: BufRead> {
    input: R,
    z: Decompress,
    ended: bool,
}

impl<R: BufRead> Read for Inflater<R> {
    fn read(&mut self, out: &mut [u8]) -> std::io::Result<usize> {
        loop {
            if self.ended || out.is_empty() {
                return Ok(0);
            }
            let buf = self.input.fill_buf()?;
            let eof = buf.is_empty();
            let (before_in, before_out) = (self.z.total_in(), self.z.total_out());
            let status = self
                .z
                .decompress(buf, out, if eof { FlushDecompress::Finish } else { FlushDecompress::None })
                .map_err(|e| std::io::Error::new(std::io::ErrorKind::InvalidData, format!("bad zlib data: {e}")))?;
            let used = (self.z.total_in() - before_in) as usize;
            let made = (self.z.total_out() - before_out) as usize;
            self.input.consume(used);
            if status == Status::StreamEnd {
                self.ended = true;
            }
            if made > 0 {
                return Ok(made);
            }
            if self.ended {
                return Ok(0);
            }
            if eof {
                return Err(std::io::Error::new(std::io::ErrorKind::UnexpectedEof, "the zlib stream is not complete"));
            }
        }
    }
}

fn exact<R: BufRead>(z: &mut Inflater<R>, n: usize) -> Result<Vec<u8>, String> {
    let mut v = vec![0u8; n];
    z.read_exact(&mut v).map_err(|e| if e.kind() == std::io::ErrorKind::UnexpectedEof { "the list ends too early".into() } else { e.to_string() })?;
    Ok(v)
}

#[derive(Debug, PartialEq)]
pub struct Unpacked {
    pub files: usize,
    pub bytes: u64,
    /// The .key files: one per pipeline.
    pub pipelines: u64,
    /// `<binary>.<meta>.<key>` from the headers of the .meta and .key files, as the emulator logs
    /// "Shader cache format 7.7.4"; none without both kinds of file.
    pub format: Option<String>,
    /// The list holds shader code: a .spv file or a profile.bin that is not empty.
    pub code: bool,
}

/// Where the files of a list go while it is read.
pub enum Dest<'a> {
    Check,
    /// An empty or missing folder.
    Folder(&'a Path),
    Memory(&'a mut Vec<(String, Vec<u8>)>),
}

/// The versions a .meta (meta, binary) or a .key (key) starts with; all files must agree.
#[derive(Default)]
struct Versions {
    meta: Option<(u32, u32)>,
    key: Option<u32>,
}

impl Versions {
    fn head_len(name: &str) -> usize {
        if name.ends_with(".meta") {
            8
        } else if name.ends_with(".key") {
            4
        } else {
            0
        }
    }

    fn see(&mut self, name: &str, head: &[u8]) -> Result<(), String> {
        let word = |i: usize| u32::from_le_bytes(head[i..i + 4].try_into().unwrap());
        let disagree = || format!("{name} is of another cache format than the files before it");
        match head.len() {
            8 => match self.meta.replace((word(0), word(4))) {
                Some(seen) if seen != (word(0), word(4)) => Err(disagree()),
                _ => Ok(()),
            },
            4 => match self.key.replace(word(0)) {
                Some(seen) if seen != word(0) => Err(disagree()),
                _ => Ok(()),
            },
            _ => Ok(()),
        }
    }

    fn format(&self) -> Option<String> {
        let ((meta, binary), key) = (self.meta?, self.key?);
        Some(format!("{binary}.{meta}.{key}"))
    }
}

/// Reads `pack` checking everything the format allows, and that every .meta and .key is of one
/// cache format; puts its files in `dest`. On an error a folder may hold some files: the caller
/// removes it.
pub fn read_pack(pack: &Path, mut dest: Dest) -> Result<Unpacked, String> {
    let file = std::fs::File::open(pack).map_err(|e| e.to_string())?;
    let mut z = Inflater { input: BufReader::with_capacity(256 * 1024, file), z: Decompress::new(true), ended: false };
    if let Dest::Folder(dest) = dest {
        std::fs::create_dir_all(dest).map_err(|e| e.to_string())?;
    }
    if exact(&mut z, MAGIC.len())? != MAGIC {
        return Err("not a shader list".into());
    }
    let mut seen = HashSet::new();
    let mut versions = Versions::default();
    let (mut total, mut pipelines, mut code) = (0u64, 0u64, false);
    loop {
        let length = u16::from_le_bytes(exact(&mut z, 2)?.try_into().unwrap()) as usize;
        if length == 0 {
            break;
        }
        if length > MAX_NAME {
            return Err(format!("a name of {length} bytes"));
        }
        let raw = exact(&mut z, length)?;
        let name = valid_name(&raw).ok_or_else(|| format!("bad name {:?}", String::from_utf8_lossy(&raw)))?.to_string();
        if seen.is_empty() && name != PROFILE {
            return Err(format!("{PROFILE} is not first"));
        }
        if !seen.insert(name.to_ascii_lowercase()) {
            return Err(format!("{name} twice"));
        }
        if name.ends_with(".key") {
            pipelines += 1;
        }
        let size = u32::from_le_bytes(exact(&mut z, 4)?.try_into().unwrap()) as u64;
        if size > MAX_ENTRY {
            return Err(format!("{name}: {size} bytes"));
        }
        code |= name.ends_with(".spv") || (name == PROFILE && size > 0);
        total += size;
        if total > MAX_UNPACKED {
            return Err("more than 1 GiB unpacked".into());
        }
        let head_len = Versions::head_len(&name);
        if size < head_len as u64 {
            return Err(format!("{name} is too short"));
        }
        let head = exact(&mut z, head_len)?;
        versions.see(&name, &head)?;
        let rest = size - head_len as u64;
        let copied = match &mut dest {
            Dest::Folder(dest) => {
                let path = dest.join(&name);
                let mut out = std::fs::OpenOptions::new().write(true).create_new(true).open(&path).map_err(|e| format!("{name}: {e}"))?;
                out.write_all(&head).map_err(|e| format!("{name}: {e}"))?;
                std::io::copy(&mut (&mut z).take(rest), &mut out)
            }
            Dest::Memory(files) => {
                let mut data = head;
                let copied = (&mut z).take(rest).read_to_end(&mut data).map(|n| n as u64);
                files.push((name, data));
                copied
            }
            Dest::Check => std::io::copy(&mut (&mut z).take(rest), &mut std::io::sink()),
        }
        .map_err(|e| e.to_string())?;
        if copied != rest {
            return Err("the list ends too early".into());
        }
    }
    if seen.is_empty() {
        return Err(format!("{PROFILE} is missing"));
    }
    let mut one = [0u8; 1];
    if z.read(&mut one).map_err(|e| e.to_string())? != 0 {
        return Err("data after the end marker".into());
    }
    if !z.input.fill_buf().map_err(|e| e.to_string())?.is_empty() {
        return Err("bytes after the zlib stream".into());
    }
    Ok(Unpacked { files: seen.len(), bytes: total, pipelines, format: versions.format(), code })
}

/// Unpacks `pack` into the empty or missing folder `dest`, one file at a time.
pub fn unpack(pack: &Path, dest: &Path) -> Result<Unpacked, String> {
    read_pack(pack, Dest::Folder(dest))
}

/// A list of `files` (`profile.bin` first, then by name, as `shader-pack.py build` writes it).
pub fn write_pack(files: &[(String, Vec<u8>)]) -> Vec<u8> {
    let mut sorted: Vec<&(String, Vec<u8>)> = files.iter().collect();
    sorted.sort_by(|a, b| (a.0 != PROFILE, &a.0).cmp(&(b.0 != PROFILE, &b.0)));
    let mut plain = MAGIC.to_vec();
    for (name, data) in sorted {
        plain.extend_from_slice(&(name.len() as u16).to_le_bytes());
        plain.extend_from_slice(name.as_bytes());
        plain.extend_from_slice(&(data.len() as u32).to_le_bytes());
        plain.extend_from_slice(data);
    }
    plain.extend_from_slice(&[0, 0]);
    let mut z = flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::default());
    z.write_all(&plain).expect("writing to memory");
    z.finish().expect("writing to memory")
}

fn hex(b: &[u8]) -> String {
    b.iter().map(|x| format!("{x:02x}")).collect()
}

pub fn file_sha256(path: &Path) -> std::io::Result<String> {
    let mut f = std::fs::File::open(path)?;
    let mut digest = Sha256::new();
    std::io::copy(&mut f, &mut digest)?;
    Ok(hex(&digest.finalize()))
}

/// The list the launcher ships.
#[derive(Debug, Clone, PartialEq)]
pub struct List {
    pub path: PathBuf,
    /// The first 16 hex digits of the file's SHA-256.
    pub id: String,
    pub pipelines: u64,
    /// The cache format of its files (`Unpacked::format`).
    pub format: Option<String>,
    /// Why the file is not a valid list; the step then fails at once.
    pub problem: Option<String>,
}

/// The list at `path`; none when there is no file.
pub fn open_list(path: &Path) -> Option<List> {
    let sha = file_sha256(path).ok()?;
    let (pipelines, format, problem) = match read_pack(path, Dest::Check) {
        Ok(u) => (u.pipelines, u.format, None),
        Err(e) => (0, None, Some(e)),
    };
    Some(List { path: path.to_path_buf(), id: sha[..16].to_string(), pipelines, format, problem })
}

// ---------- The emulator in prepare mode ----------

/// What the emulator logged in prepare mode.
#[derive(Debug, Default, Clone, PartialEq)]
pub struct PrepareLog {
    pub preload: Option<(u64, u64)>,
    /// Every phase of the import: the index of the game's shaders, the rebuild, the merge.
    pub import: Option<(u64, u64)>,
    /// Shaders rebuilt from the game's files, of those the list names.
    pub rebuilt: Option<(u64, u64)>,
    /// Shaders that cannot be rebuilt and why, from the summary line.
    pub not_rebuilt: Vec<(u64, String)>,
    /// Added, already present, skipped.
    pub imported: Option<(u64, u64, u64)>,
    pub not_imported: Option<String>,
    pub prepared: bool,
    pub crashed: bool,
}

fn after<'a>(line: &'a str, marker: &str) -> Option<&'a str> {
    line.find(marker).map(|i| line[i + marker.len()..].trim())
}

fn fraction(s: &str) -> Option<(u64, u64)> {
    let (a, b) = s.split_whitespace().next()?.split_once('/')?;
    Some((a.parse().ok()?, b.parse().ok()?))
}

/// "<count> shaders cannot be rebuilt: <reason>"; not the line of one shader ("Shader 0x… cannot …").
fn not_rebuilt(line: &str) -> Option<(u64, String)> {
    const MARK: &str = " cannot be rebuilt: ";
    let at = line.find(MARK)?;
    let before = line[..at].trim_end();
    let before = before.strip_suffix("shaders").or_else(|| before.strip_suffix("shader"))?;
    let count = before.split_whitespace().last()?.parse().ok()?;
    Some((count, line[at + MARK.len()..].trim().to_string()))
}

pub fn read_log(text: &str) -> PrepareLog {
    let mut r = PrepareLog::default();
    for line in text.lines() {
        if let Some(p) = after(line, "Preloading pipelines ").and_then(fraction) {
            r.preload = Some(p);
        } else if let Some(p) = after(line, "Importing shader pack ").and_then(fraction) {
            r.import = Some(p);
        } else if let Some(s) = after(line, "Rebuilt ") {
            let n: Vec<u64> = s.split_whitespace().take(3).filter_map(|w| w.parse().ok()).collect();
            if n.len() == 2 {
                r.rebuilt = Some((n[0], n[1]));
            }
        } else if let Some(n) = not_rebuilt(line) {
            r.not_rebuilt.push(n);
        } else if let Some(s) = after(line, "Shader pack imported: ") {
            let n: Vec<u64> = s.split(|c: char| !c.is_ascii_digit()).filter_map(|w| w.parse().ok()).collect();
            if r.imported.is_none() && n.len() >= 3 {
                r.imported = Some((n[0], n[1], n[2]));
            }
        } else if let Some(why) = after(line, "Shader pack not imported: ") {
            r.not_imported.get_or_insert_with(|| why.to_string());
        } else if line.contains("Shaders prepared") {
            r.prepared = true;
        } else if line.contains("Unhandled Exception") || line.contains("Assertion Failed") {
            r.crashed = true;
        }
    }
    r
}

/// The overall percentage while the emulator runs: 5 once the list is unpacked, then the cache
/// already there, then the import (index, rebuild and merge), up to 99.
pub fn percent(log: &PrepareLog) -> u32 {
    let part = |p: Option<(u64, u64)>| p.map_or(0.0, |(d, t)| if t == 0 { 1.0 } else { (d as f64 / t as f64).min(1.0) });
    let import = if log.imported.is_some() || log.not_imported.is_some() { 1.0 } else { part(log.import) };
    let preload = if log.import.is_some() || import == 1.0 { 1.0 } else { part(log.preload) };
    (5.0 + 5.0 * preload + 89.0 * import).floor() as u32
}

#[derive(Debug, PartialEq)]
pub struct RunOutcome {
    pub code: Option<i32>,
    pub timed_out: bool,
    pub cancelled: bool,
    pub log: PrepareLog,
    pub took: Duration,
}

impl RunOutcome {
    pub fn ok(&self) -> bool {
        self.code == Some(0) && self.log.prepared && !self.timed_out && !self.cancelled
    }
}

/// Starts the emulator with `spawn` (prepare mode, the log already rotated), follows `log_file`
/// and waits for the exit; kills it on `cancel` or after `timeout`. The child sits in `slot` so
/// that another thread can kill it.
pub fn run_prepare(
    spawn: &mut dyn FnMut() -> Result<Child, Msg>,
    log_file: &Path,
    timeout: Duration,
    slot: &Mutex<Option<Owned>>,
    cancel: &AtomicBool,
    on_log: &mut dyn FnMut(&PrepareLog),
) -> Result<RunOutcome, Msg> {
    let started = Instant::now();
    *slot.lock().unwrap() = Some(Owned::new(spawn()?));
    let read = || std::fs::read(log_file).map(|b| read_log(&String::from_utf8_lossy(&b))).unwrap_or_default();
    let (mut timed_out, mut cancelled) = (false, false);
    let code = loop {
        std::thread::sleep(Duration::from_millis(250));
        on_log(&read());
        let mut guard = slot.lock().unwrap();
        let Some(c) = guard.as_mut() else { break None };
        match c.child.try_wait() {
            Ok(Some(status)) => break status.code(),
            Ok(None) => {}
            Err(_) => break None,
        }
        cancelled = cancel.load(Ordering::SeqCst);
        timed_out = started.elapsed() >= timeout;
        if cancelled || timed_out {
            c.kill();
            break None;
        }
    };
    drop(slot.lock().unwrap().take());
    cancelled |= cancel.load(Ordering::SeqCst);
    let log = read();
    on_log(&log);
    Ok(RunOutcome { code, timed_out, cancelled, log, took: started.elapsed() })
}

// ---------- What this PC prepared ----------

/// The list last prepared into the cache, in `launcher.json`: its id and the game it was
/// prepared for (`shaders.rs`).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct AppliedList {
    pub id: String,
    pub game: String,
    /// Pipelines the merge added; null when the emulator did not merge it.
    pub added: Option<u64>,
}

/// Where everything is, and how to start the emulator in prepare mode.
pub struct Ctx<'a> {
    /// `<user>\cache\CUSA11182`.
    pub cache: &'a Path,
    pub log_file: &'a Path,
    pub cancel: &'a AtomicBool,
    pub child: &'a Mutex<Option<Owned>>,
    pub spawn: &'a mut dyn FnMut() -> Result<Child, Msg>,
    pub log: &'a dyn Fn(Msg),
}

/// The folder the emulator merges and deletes, next to the cache.
pub fn import_dir(cache: &Path) -> PathBuf {
    cache.with_file_name(format!("{}.import", cache.file_name().unwrap_or_default().to_string_lossy()))
}

fn temp_dir(cache: &Path) -> PathBuf {
    cache.with_file_name(format!("{}.import-tmp", cache.file_name().unwrap_or_default().to_string_lossy()))
}

/// How long a rename waits for another program to let go of the files.
const RENAME_WAIT: Duration = Duration::from_secs(10);

/// Renames `from` to `to`. Right after the files were written another program (an antivirus
/// scanning them) may still hold one open, and Windows refuses with "access denied" until it
/// lets go: that is tried again for up to `RENAME_WAIT`.
fn rename_patiently(from: &Path, to: &Path) -> std::io::Result<()> {
    let started = Instant::now();
    loop {
        match std::fs::rename(from, to) {
            Err(e) if e.kind() == std::io::ErrorKind::PermissionDenied && started.elapsed() < RENAME_WAIT => {
                std::thread::sleep(Duration::from_millis(100))
            }
            r => return r,
        }
    }
}

/// Removes what a preparation stopped half-way leaves next to the cache.
pub fn clean_import(cache: &Path) {
    for d in [import_dir(cache), temp_dir(cache)] {
        if d.exists() {
            let _ = std::fs::remove_dir_all(&d);
        }
    }
}

fn run_failure(o: &RunOutcome) -> Msg {
    if o.cancelled {
        Msg::new("backend.shaders_cancelled", "Preparing the shaders was stopped.")
    } else if o.timed_out {
        Msg::new("backend.shaders_timeout", "Preparing the shaders took more than 10 minutes and was stopped.")
    } else {
        let code = o.code.map_or("none".to_string(), |c| format!("{c:#x}"));
        Msg::new("backend.shaders_emulator_exit", format!("The emulator stopped while preparing the shaders (exit code {code}).")).with("code", code)
    }
}

/// Why a list that does not read is never handed to the emulator.
pub fn damaged(detail: &str) -> Msg {
    Msg::new("backend.shaders_bad_pack", format!("The shader list of this launcher is damaged: {detail}")).with("detail", detail)
}

#[derive(Debug, PartialEq)]
pub struct Failure {
    pub reason: Msg,
    /// The list itself is at fault: trying again cannot help.
    pub refused: bool,
}

fn fail(reason: Msg) -> Failure {
    Failure { reason, refused: false }
}

/// Unpacks `list` next to the cache and runs the emulator in prepare mode, which rebuilds the
/// shaders and merges the pipelines. `progress` gets the overall percentage. Returns the pipelines
/// added, none when the emulator handled the list without merging it.
pub fn apply(ctx: &mut Ctx, list: &List, progress: &mut dyn FnMut(u32)) -> Result<Option<u64>, Failure> {
    let bad = |d: &str| Failure { reason: damaged(d), refused: true };
    if let Some(d) = &list.problem {
        return Err(bad(d));
    }
    clean_import(ctx.cache);
    progress(0);
    let temp = temp_dir(ctx.cache);
    if let Err(d) = unpack(&list.path, &temp) {
        let _ = std::fs::remove_dir_all(&temp);
        return Err(bad(&d));
    }
    rename_patiently(&temp, &import_dir(ctx.cache)).map_err(|e| {
        let _ = std::fs::remove_dir_all(&temp);
        fail(crate::error::BackendError::io_path(import_dir(ctx.cache).display(), e).msg())
    })?;
    let mut shown = u32::MAX;
    let mut tell = |pct: u32| {
        if pct != shown {
            shown = pct;
            progress(pct);
        }
    };
    tell(5);
    let outcome = run_prepare(ctx.spawn, ctx.log_file, PREPARE_TIMEOUT, ctx.child, ctx.cancel, &mut |l| tell(percent(l)));
    clean_import(ctx.cache);
    let o = outcome.map_err(fail)?;
    if !o.ok() {
        return Err(fail(run_failure(&o)));
    }
    if let Some((done, of)) = o.log.rebuilt {
        (ctx.log)(
            Msg::new("log.event.shaderPackRebuilt", format!("Shaders: {done} of {of} shaders rebuilt from the game files"))
                .with("count", done)
                .with("total", of),
        );
    }
    for (count, why) in &o.log.not_rebuilt {
        (ctx.log)(
            Msg::new("log.event.shaderPackNotRebuilt", format!("Shaders: {count} shaders cannot be rebuilt: {why}"))
                .with("count", *count)
                .with("reason", why.as_str()),
        );
    }
    match (&o.log.imported, &o.log.not_imported) {
        (Some((a, b, c)), _) => {
            (ctx.log)(
                Msg::new(
                    "log.event.shaderPackImported",
                    format!("Shaders: list {} merged, {a} pipelines added, {b} already present, {c} skipped ({} s)", list.id, o.took.as_secs()),
                )
                .with("id", list.id.as_str())
                .with("added", *a)
                .with("present", *b)
                .with("skipped", *c)
                .with("duration", seconds(o.took.as_secs())),
            );
            Ok(Some(*a))
        }
        (None, Some(why)) => {
            (ctx.log)(
                Msg::new("log.event.shaderPackNotImported", format!("Shaders: list {} not merged: {why}", list.id))
                    .with("id", list.id.as_str())
                    .with("reason", why.as_str()),
            );
            Ok(None)
        }
        (None, None) => Err(fail(Msg::new("backend.shaders_not_seen", "The emulator did not find the shader list."))),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use flate2::write::ZlibEncoder;
    use flate2::Compression;
    use std::io::Write;

    fn temp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("fzh-shaderpack-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    fn raw_pack(entries: &[(&[u8], &[u8])], end: bool) -> Vec<u8> {
        let mut plain = MAGIC.to_vec();
        for (name, data) in entries {
            plain.extend_from_slice(&(name.len() as u16).to_le_bytes());
            plain.extend_from_slice(name);
            plain.extend_from_slice(&(data.len() as u32).to_le_bytes());
            plain.extend_from_slice(data);
        }
        if end {
            plain.extend_from_slice(&[0, 0]);
        }
        plain
    }

    fn zlib(plain: &[u8]) -> Vec<u8> {
        let mut z = ZlibEncoder::new(Vec::new(), Compression::best());
        z.write_all(plain).unwrap();
        z.finish().unwrap()
    }

    const KEY: &[u8] = b"\x04\0\0\0key";
    const META: &[u8] = b"\x07\0\0\0\x07\0\0\0meta";

    fn good() -> Vec<(&'static [u8], &'static [u8])> {
        vec![(b"profile.bin", b"profile"), (b"0x01.key", KEY), (b"0x01.meta", META), (b"0x01_0.spv", &[7u8; 70000])]
    }

    fn try_unpack(dir: &Path, bytes: &[u8]) -> Result<Unpacked, String> {
        let pack = dir.join("p.fzhpack");
        std::fs::write(&pack, bytes).unwrap();
        let out = dir.join("out");
        let _ = std::fs::remove_dir_all(&out);
        unpack(&pack, &out)
    }

    #[test]
    fn unpacks_a_good_list_and_refuses_the_rest() {
        let dir = temp("unpack");
        let ok = try_unpack(&dir, &zlib(&raw_pack(&good(), true))).unwrap();
        assert_eq!(ok, Unpacked { files: 4, bytes: 7 + 7 + 12 + 70000, pipelines: 1, format: Some("7.7.4".into()), code: true });
        assert_eq!(std::fs::read(dir.join("out").join("0x01.meta")).unwrap(), META);
        assert_eq!(std::fs::read(dir.join("out").join("0x01_0.spv")).unwrap(), vec![7u8; 70000]);

        let fixture = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/fixtures/shaderpack/test.fzhpack");
        let out = dir.join("fixture");
        assert_eq!(unpack(&fixture, &out).unwrap().files, 4);
        assert!(out.join(PROFILE).is_file());

        let refused = |bytes: Vec<u8>, why: &str| {
            let e = try_unpack(&dir, &bytes).unwrap_err();
            assert!(e.contains(why), "{e} / {why}");
        };
        let mut bad_magic = raw_pack(&good(), true);
        bad_magic[0] = b'X';
        refused(zlib(&bad_magic), "not a shader list");
        let mut e = good();
        e.swap(0, 1);
        refused(zlib(&raw_pack(&e, true)), "is not first");
        refused(zlib(&raw_pack(&[(b"profile.bin", b"p"), (b"../x.key", b"k")], true)), "bad name");
        refused(zlib(&raw_pack(&[(b"profile.bin", b"p"), (b"a.exe", b"k")], true)), "bad name");
        refused(zlib(&raw_pack(&[(b"profile.bin", b"p"), (b"CON.key", b"k")], true)), "bad name");
        refused(zlib(&raw_pack(&[(b"profile.bin", b"p"), (b"x.key", KEY), (b"X.key", KEY)], true)), "twice");
        refused(zlib(&raw_pack(&[(b"profile.bin", b"p"), (b"x.key", KEY), (b"x.key", KEY)], true)), "twice");
        refused(zlib(&raw_pack(&[(b"profile.bin", b"p"), (b"x.key", b"k")], true)), "too short");
        refused(zlib(&raw_pack(&[(b"profile.bin", b""), (b"x.key", KEY), (b"y.key", b"\x05\0\0\0")], true)), "another cache format");
        refused(zlib(&raw_pack(&[(b"profile.bin", b""), (b"x.meta", META), (b"y.meta", b"\x07\0\0\0\x08\0\0\0")], true)), "another cache format");
        refused(zlib(&raw_pack(&[(&[b'a'; 65], b"p")], true)), "a name of 65 bytes");
        refused(zlib(&raw_pack(&[], true)), "is missing");
        let mut big = MAGIC.to_vec();
        big.extend_from_slice(&11u16.to_le_bytes());
        big.extend_from_slice(b"profile.bin");
        big.extend_from_slice(&((64u32 << 20) + 1).to_le_bytes());
        refused(zlib(&big), "bytes");
        refused(zlib(&raw_pack(&good(), false)), "ends too early");
        let mut after = raw_pack(&good(), true);
        after.push(1);
        refused(zlib(&after), "after the end marker");
        let mut trailing = zlib(&raw_pack(&good(), true));
        trailing.push(0);
        refused(trailing, "after the zlib stream");
        let whole = zlib(&raw_pack(&good(), true));
        refused(whole[..whole.len() - 3].to_vec(), "not complete");
        refused(whole[..whole.len() / 2].to_vec(), "");
        refused(b"not zlib at all".to_vec(), "zlib");
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn more_than_a_gibibyte_unpacked_is_refused() {
        let dir = temp("huge");
        let mut plain = MAGIC.to_vec();
        let blob = vec![0u8; 64 << 20];
        for i in 0..17 {
            let name = if i == 0 { "profile.bin".to_string() } else { format!("{i:02}.spv") };
            plain.extend_from_slice(&(name.len() as u16).to_le_bytes());
            plain.extend_from_slice(name.as_bytes());
            plain.extend_from_slice(&(blob.len() as u32).to_le_bytes());
            plain.extend_from_slice(&blob);
        }
        let e = try_unpack(&dir, &zlib(&plain)).unwrap_err();
        assert!(e.contains("1 GiB"), "{e}");
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn the_list_id_is_its_sha256_and_a_missing_file_is_no_list() {
        let dir = temp("list");
        assert_eq!(open_list(&dir.join("CUSA11182.fzhpack")), None);
        let bytes = zlib(&raw_pack(&[(b"profile.bin", b""), (b"0x01.key", KEY), (b"0x02.key", KEY), (b"0x01.meta", META)], true));
        let path = dir.join("CUSA11182.fzhpack");
        std::fs::write(&path, &bytes).unwrap();
        let list = open_list(&path).unwrap();
        assert_eq!(list.id, hex(&Sha256::digest(&bytes))[..16]);
        assert_eq!((list.pipelines, list.format.as_deref(), list.problem.clone()), (2, Some("7.7.4"), None));
        std::fs::write(&path, b"not a list").unwrap();
        let broken = open_list(&path).unwrap();
        assert_ne!(broken.id, list.id);
        assert!(broken.problem.is_some());
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn writes_a_list_that_reads_back_into_memory() {
        let dir = temp("write");
        let files = vec![("0x02.meta".to_string(), META.to_vec()), ("profile.bin".to_string(), Vec::new()), ("0x01.key".to_string(), KEY.to_vec())];
        let path = dir.join("w.fzhpack");
        std::fs::write(&path, write_pack(&files)).unwrap();
        let mut back = Vec::new();
        let u = read_pack(&path, Dest::Memory(&mut back)).unwrap();
        assert_eq!((u.files, u.pipelines, u.format.as_deref(), u.code), (3, 1, Some("7.7.4"), false));
        let names: Vec<&str> = back.iter().map(|(n, _)| n.as_str()).collect();
        assert_eq!(names, ["profile.bin", "0x01.key", "0x02.meta"]);
        assert_eq!(back[2].1, META);
        assert_eq!(write_pack(&back), write_pack(&files));
        let _ = std::fs::remove_dir_all(&dir);
    }

    const LOG: &str = "\
[Loader] <Info> (shadPS4:Main) emulator.cpp:335 Run: Revision 110a31adbde3972f9a5c7744c7e02a3492aa10dc
[Render] <Info> (shadPS4:Main) vk_pipeline_serialization.cpp:745 WarmUp: Shader cache format 7.7.4
[Render] <Info> () vk_shader_rebuild.cpp:219 lambda: Indexing game shaders 3/9
[Render] <Info> () vk_shader_rebuild.cpp:222 lambda: Importing shader pack 28/85
[Render] <Warning> (shadPS4:Main) vk_shader_rebuild.cpp:279 RebuildShaders: Shader 0x6f76839970dc08ee_0 cannot be rebuilt: its meta was saved before the vertex inputs' V#s were kept
[Render] <Warning> (shadPS4:Main) vk_shader_rebuild.cpp:290 RebuildShaders: 576 shaders cannot be rebuilt: its meta was saved before the vertex inputs' V#s were kept
[Render] <Info> (shadPS4:Main) vk_shader_rebuild.cpp:297 RebuildShaders: Rebuilt 948 of 1524 shaders from the game's files in 1.2 s (1.2 s on 24 threads, 0.0 s before)
";

    #[test]
    fn prepare_logs() {
        let l = read_log(LOG);
        assert_eq!((l.import, l.rebuilt, l.imported, l.prepared), (Some((28, 85)), Some((948, 1524)), None, false));
        assert_eq!(l.not_rebuilt, vec![(576, "its meta was saved before the vertex inputs' V#s were kept".to_string())]);
        assert_eq!(percent(&l), 5 + 5 + 29);
        let done = format!("{LOG}[Render] <Info> (shadPS4:Main) vk_pipeline_serialization.cpp:723 ImportShaderPack: Shader pack imported: 53 pipelines added, 0 already present, 0 skipped\n[Render] <Info> (shadPS4:Main) vk_pipeline_cache.cpp:344 PipelineCache: Shaders prepared\n");
        let d = read_log(&done);
        assert_eq!((d.imported, d.prepared, d.not_imported.as_deref()), (Some((53, 0, 0)), true, None));
        assert_eq!(percent(&d), 99);
        let no = read_log("[Render] <Warning> (shadPS4:Main) a.cpp:713 ImportShaderPack: Shader pack not imported: it was made by another version of the emulator\nx Shaders prepared\n");
        assert_eq!((no.not_imported.as_deref(), no.prepared, percent(&no)), (Some("it was made by another version of the emulator"), true, 99));
        assert_eq!(percent(&read_log("")), 5);
        assert_eq!(percent(&read_log("x Preloading pipelines 50/100\n")), 7);
        assert!(read_log("x Unhandled Exception code 0xc0000005\n").crashed);
        assert_eq!(read_log("x 1 shader cannot be rebuilt: the game's files were not read\n").not_rebuilt, vec![(1, "the game's files were not read".to_string())]);
    }

    #[cfg(windows)]
    #[test]
    fn a_rename_waits_for_a_file_held_open() {
        use std::os::windows::fs::OpenOptionsExt;
        let dir = temp("rename");
        let from = dir.join("CUSA11182.import-tmp");
        std::fs::create_dir_all(&from).unwrap();
        std::fs::write(from.join("a.spv"), b"x").unwrap();
        let held = std::fs::OpenOptions::new().read(true).share_mode(0).open(from.join("a.spv")).unwrap();
        let to = dir.join("CUSA11182.import");
        assert_eq!(std::fs::rename(&from, &to).unwrap_err().kind(), std::io::ErrorKind::PermissionDenied);
        let release = std::thread::spawn(move || {
            std::thread::sleep(Duration::from_millis(500));
            drop(held);
        });
        rename_patiently(&from, &to).unwrap();
        release.join().unwrap();
        assert!(to.join("a.spv").is_file() && !from.exists());
        assert!(rename_patiently(&dir.join("missing"), &dir.join("other")).is_err());
        assert_eq!(import_dir(Path::new("C:\\u\\cache\\CUSA11182")), Path::new("C:\\u\\cache\\CUSA11182.import"));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn a_refused_list_never_starts_the_emulator() {
        let dir = temp("refused");
        let cache = dir.join("cache").join("CUSA11182");
        let (cancel, child) = (AtomicBool::new(false), Mutex::new(None));
        let mut started = false;
        let mut spawn = || -> Result<Child, Msg> {
            started = true;
            Err(Msg::raw("no"))
        };
        let say = |_: Msg| {};
        let mut ctx = Ctx { cache: &cache, log_file: &dir.join("log.txt"), cancel: &cancel, child: &child, spawn: &mut spawn, log: &say };
        let path = dir.join("bad.fzhpack");
        std::fs::write(&path, b"junk").unwrap();
        let list = open_list(&path).unwrap();
        let f = apply(&mut ctx, &list, &mut |_| {}).unwrap_err();
        assert!(f.refused && f.reason.key == "backend.shaders_bad_pack", "{f:?}");
        let good = dir.join("good.fzhpack");
        std::fs::write(&good, zlib(&raw_pack(&[(b"profile.bin", b""), (b"0x01.key", KEY)], true))).unwrap();
        let f = apply(&mut ctx, &open_list(&good).unwrap(), &mut |_| {}).unwrap_err();
        assert!(!f.refused && f.reason.message == "no", "{f:?}");
        drop(ctx);
        assert!(started);
        assert!(!import_dir(&cache).exists() && !temp_dir(&cache).exists());
        let _ = std::fs::remove_dir_all(&dir);
    }
}
