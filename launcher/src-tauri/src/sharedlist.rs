//! The shared shader list (docs/launcher-contract.md, "Shared shader list"): a code-free list that
//! the server builds from what players' launchers sent, published only where at least two accounts
//! sent identical bytes, and signed by the server. The launcher fetches it at start and after a
//! sign-in, checks the signature against the key it was built with and the container, and prepares
//! it merged with the list it ships (`shaders.rs`, `shaderpack.rs`). PLAY waits only while a newer
//! list downloads; a server that is slow or does not answer leaves things as they were.
//!
//! Sending: after the game closed and at start, the .key and .meta files of the player's cache
//! that no list has yet go to the server in use, as the signed-in account's, for the cache formats
//! in `UPLOAD_FORMATS` only: 9.10.7, whose files the emulator writes field by field (nothing of its
//! memory, the same bytes for the same shader on any PC, no native code), as it has since 7.7.4.
//! Never the formats before 7.7.4, whose files carry bytes of the emulator's memory.

use crate::error::{self, Msg};
use crate::instance::Server;
use crate::layout::{Layout, TITLE_ID};
use crate::shaderpack::{self, Dest, List, PROFILE};
use crate::shadnet::connection;
use crate::store::{self, LauncherFile};
use crate::{backend_api, commands, game, log, shaders, vault, AppState};
use minisign_verify::{PublicKey, Signature};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::{BTreeMap, BTreeSet, HashSet};
use std::io::{Read, Write};
use std::path::Path;
use std::sync::atomic::Ordering;
use std::sync::{Condvar, Mutex};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};
use tauri::{AppHandle, Manager};

/// The public key of the lists' signatures (minisign, base64) until the owner sets the real one
/// (docs/releasing.md): the launcher then fetches no list.
pub const PUBKEY_PLACEHOLDER: &str = "SHADER-LIST-PUBLIC-KEY-NOT-SET";
const PUBLIC_KEY: &str = "RWRWDf358sT7hGkxfnIriGWHecvOZfBPFcnCg5wYV1Ocg3rflsqQcPc8";
/// Cache formats whose files are sent: see the module's note.
const UPLOAD_FORMATS: &[&str] = &["9.10.7"];

const CONNECT_TIMEOUT: Duration = Duration::from_secs(5);
const MANIFEST_TIMEOUT: Duration = Duration::from_secs(10);
const DOWNLOAD_TIMEOUT: Duration = Duration::from_secs(60);
const SEND_TIMEOUT: Duration = Duration::from_secs(60);
const MAX_MANIFEST: usize = 64 * 1024;
const MAX_LIST: u64 = 64 << 20;
const MAX_REPLY: usize = 64 * 1024;
/// What one request sends at most, and the requests of one round (the server takes a list of at
/// most 1 MiB, 4 MiB unpacked and 1,000 files, 64 KiB each).
const BATCH_FILES: usize = 600;
const BATCH_BYTES: usize = 3 << 20;
const MAX_BODY: usize = 1 << 20;
const MAX_FILE: usize = 64 * 1024;
const BATCHES_PER_ROUND: usize = 4;
const FIRST_BACKOFF: u64 = 15 * 60;
const MAX_BACKOFF: u64 = 24 * 3600;

fn debug_env(name: &str) -> Option<String> {
    if cfg!(debug_assertions) {
        std::env::var(name).ok().filter(|v| !v.trim().is_empty())
    } else {
        None
    }
}

/// The key lists are checked with; `FZH_SHADER_LIST_PUBKEY` in a debug build.
fn public_key() -> Option<String> {
    debug_env("FZH_SHADER_LIST_PUBKEY").or_else(|| (PUBLIC_KEY != PUBKEY_PLACEHOLDER).then(|| PUBLIC_KEY.to_string()))
}

/// `FZH_SHADER_UPLOAD_FORMATS` (comma-separated) in a debug build, for tests against a local server.
fn upload_formats() -> Vec<String> {
    match debug_env("FZH_SHADER_UPLOAD_FORMATS") {
        Some(list) => list.split(',').map(|f| f.trim().to_string()).filter(|f| !f.is_empty()).collect(),
        None => UPLOAD_FORMATS.iter().map(|f| f.to_string()).collect(),
    }
}

fn now() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_secs())
}

fn sha256_hex(bytes: &[u8]) -> String {
    Sha256::digest(bytes).iter().map(|b| format!("{b:02x}")).collect()
}

// ---------- HTTP ----------

#[derive(Debug, PartialEq)]
struct Reply {
    status: u16,
    body: Vec<u8>,
}

fn dechunk(mut body: &[u8]) -> Result<Vec<u8>, String> {
    let mut out = Vec::new();
    loop {
        let line_end = body.windows(2).position(|w| w == b"\r\n").ok_or("the answer ends too early")?;
        let size_text = String::from_utf8_lossy(&body[..line_end]);
        let size = usize::from_str_radix(size_text.split(';').next().unwrap_or("").trim(), 16).map_err(|_| "the answer is not readable")?;
        body = &body[line_end + 2..];
        if size == 0 {
            return Ok(out);
        }
        if body.len() < size + 2 {
            return Err("the answer ends too early".into());
        }
        out.extend_from_slice(&body[..size]);
        body = &body[size + 2..];
    }
}

fn parse_reply(raw: &[u8]) -> Result<Reply, String> {
    let status = backend_api::status_code(raw).ok_or("the server's answer is not HTTP")?;
    let split = raw.windows(4).position(|w| w == b"\r\n\r\n").ok_or("the answer ends too early")?;
    let head = String::from_utf8_lossy(&raw[..split]).to_ascii_lowercase();
    let header = |name: &str| head.lines().find_map(|l| l.strip_prefix(name).map(|v| v.trim().to_string()));
    let rest = &raw[split + 4..];
    let body = if header("transfer-encoding:").is_some_and(|v| v.contains("chunked")) {
        dechunk(rest)?
    } else if let Some(length) = header("content-length:").and_then(|v| v.parse::<usize>().ok()) {
        rest.get(..length).ok_or("the answer ends too early")?.to_vec()
    } else {
        rest.to_vec()
    };
    Ok(Reply { status, body })
}

/// One request to the backend port of `server`, answered within `timeout` and in at most `max`
/// bytes of body. The reasons name no address: they go to the log.
fn http(server: &str, method: &str, path: &str, headers: &[(&str, String)], body: &[u8], timeout: Duration, max: usize) -> Result<Reply, String> {
    let deadline = Instant::now() + timeout;
    let left = || deadline.saturating_duration_since(Instant::now()).max(Duration::from_millis(1));
    let at = Server::of(server);
    let mut stream = connection::connect(&at.host, at.backend, CONNECT_TIMEOUT.min(left())).map_err(|_| "the server did not answer".to_string())?;
    let mut head = format!(
        "{method} {path} HTTP/1.1\r\nHost: {}\r\nConnection: close\r\nAccept-Encoding: identity\r\n",
        backend_api::host_header(&at.host, at.backend)
    );
    for (name, value) in headers {
        head.push_str(&format!("{name}: {value}\r\n"));
    }
    if method == "POST" {
        head.push_str(&format!("Content-Length: {}\r\n", body.len()));
    }
    head.push_str("\r\n");
    let lost = |e: std::io::Error| match e.kind() {
        std::io::ErrorKind::TimedOut | std::io::ErrorKind::WouldBlock => "the server took too long to answer".to_string(),
        _ => "the connection to the server was lost".to_string(),
    };
    stream.set_write_timeout(Some(left())).map_err(lost)?;
    stream.write_all(head.as_bytes()).and_then(|_| stream.write_all(body)).map_err(lost)?;
    let mut raw = Vec::new();
    let mut buf = vec![0u8; 64 * 1024];
    loop {
        if Instant::now() >= deadline {
            return Err("the server took too long to answer".into());
        }
        stream.set_read_timeout(Some(left())).map_err(lost)?;
        match stream.read(&mut buf) {
            Ok(0) => break,
            Ok(n) => raw.extend_from_slice(&buf[..n]),
            Err(e) => return Err(lost(e)),
        }
        if raw.len() > max + 16 * 1024 {
            return Err("the server's answer is too large".into());
        }
    }
    parse_reply(&raw)
}

fn list_path(game: &str, format: &str, what: &str) -> String {
    format!("/shaders/v1/{game}/{format}/{what}")
}

/// What the server says of its current list (`GET .../manifest`).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Manifest {
    pub game: String,
    pub format: String,
    pub revision: u64,
    pub id: String,
    pub size: u64,
    pub sha256: String,
    pub pipelines: u64,
    pub signature: String,
}

/// The shared list kept in `<data>\shaders\shared.fzhpack`, in `launcher.json`: its manifest and
/// the server it came from (`vault::server_key`).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct SharedRecord {
    pub server: String,
    #[serde(flatten)]
    pub manifest: Manifest,
}

/// `None`: this server has no list for the game and format (404, as one without the feature).
fn fetch_manifest(server: &str, format: &str) -> Result<Option<Manifest>, String> {
    let r = http(server, "GET", &list_path(TITLE_ID, format, "manifest"), &[], &[], MANIFEST_TIMEOUT, MAX_MANIFEST)?;
    match r.status {
        200 => serde_json::from_slice(&r.body).map(Some).map_err(|_| "the server's answer is not a list manifest".into()),
        404 => Ok(None),
        code => Err(format!("the server answered HTTP {code}")),
    }
}

// ---------- Checks ----------

fn trusted_comment(m: &Manifest) -> String {
    format!("fzh-shader-list game={} format={} revision={} id={} pipelines={}", m.game, m.format, m.revision, m.id, m.pipelines)
}

/// The list's bytes against what the manifest announces and its signature with `key`.
pub fn verify(bytes: &[u8], m: &Manifest, game: &str, format: &str, key: &str) -> Result<(), String> {
    if m.game != game || m.format != format {
        return Err("it is for another game or cache format".into());
    }
    if bytes.len() as u64 != m.size {
        return Err("its size is not the one announced".into());
    }
    let sha = sha256_hex(bytes);
    if sha != m.sha256 || m.id != sha[..16] {
        return Err("its checksum is not the one announced".into());
    }
    let public = PublicKey::from_base64(key).map_err(|_| "the launcher's key cannot be read".to_string())?;
    let signature = Signature::decode(&m.signature).map_err(|_| "its signature cannot be read".to_string())?;
    public.verify(bytes, &signature, true).map_err(|_| "its signature is not valid".to_string())?;
    if signature.trusted_comment() != trusted_comment(m) {
        return Err("its signature is for another list".into());
    }
    Ok(())
}

/// The list file at `path` as the emulator may get it: a valid container of .key and .meta files
/// of `format`, an empty profile.bin, the pipelines announced.
fn check_container(path: &Path, m: &Manifest) -> Result<(), String> {
    let u = shaderpack::read_pack(path, Dest::Check)?;
    if u.code {
        return Err("it holds shader code".into());
    }
    if u.format.as_deref().is_some_and(|f| f != m.format) {
        return Err("its files are of another cache format".into());
    }
    if u.pipelines != m.pipelines {
        return Err("it holds other pipelines than announced".into());
    }
    Ok(())
}

/// `<binary>.<meta>.<key>` of the cache's own files, as `shaderpack::read_pack` reads a list's.
pub fn cache_format(cache: &Path) -> Option<String> {
    let mut meta = None;
    let mut key = None;
    for entry in std::fs::read_dir(cache).ok()?.flatten() {
        let name = entry.file_name().to_string_lossy().to_string();
        let want = if name.ends_with(".meta") && meta.is_none() {
            8
        } else if name.ends_with(".key") && key.is_none() {
            4
        } else {
            continue;
        };
        let mut head = vec![0u8; want];
        if std::fs::File::open(entry.path()).and_then(|mut f| f.read_exact(&mut head)).is_err() {
            continue;
        }
        let word = |i: usize| u32::from_le_bytes(head[i..i + 4].try_into().unwrap());
        if want == 8 {
            meta = Some((word(0), word(4)));
        } else {
            key = Some(word(0));
        }
        if meta.is_some() && key.is_some() {
            break;
        }
    }
    let ((meta, binary), key) = (meta?, key?);
    Some(format!("{binary}.{meta}.{key}"))
}

/// The cache format the emulator the launcher ships writes: the one of the list it ships (made
/// from a cache of that emulator, docs/releasing.md), else the one of the player's cache.
pub fn wanted_format(layout: &Layout, bundled: Option<&List>) -> Option<String> {
    bundled.filter(|b| b.problem.is_none()).and_then(|b| b.format.clone()).or_else(|| cache_format(&layout.shader_cache()))
}

/// The list to prepare: the bundled one merged with the shared one when a shared list of the
/// right format is kept and still passes every check; otherwise the bundled one.
pub fn effective(layout: &Layout, file: &LauncherFile) -> Option<List> {
    let bundled = shaderpack::open_list(&layout.shader_list);
    match kept_list(layout, file, bundled.as_ref()) {
        Some(_) => merge(layout, bundled.as_ref()).ok().or(bundled),
        None => bundled,
    }
}

fn kept_list(layout: &Layout, file: &LauncherFile, bundled: Option<&List>) -> Option<SharedRecord> {
    let record = file.shared_shader_list.clone()?;
    let format = wanted_format(layout, bundled)?;
    let bytes = std::fs::read(layout.shared_list()).ok()?;
    verify(&bytes, &record.manifest, TITLE_ID, &format, &public_key()?).ok()?;
    check_container(&layout.shared_list(), &record.manifest).ok()?;
    Some(record)
}

/// The bundled list and the shared one in one file (`<data>\shaders\CUSA11182.fzhpack`); a file
/// both name keeps the bundled list's bytes. Written only when it changes, so its id stays.
fn merge(layout: &Layout, bundled: Option<&List>) -> Result<List, String> {
    let mut files = Vec::new();
    if let Some(b) = bundled.filter(|b| b.problem.is_none()) {
        shaderpack::read_pack(&b.path, Dest::Memory(&mut files))?;
    }
    let mut names: HashSet<String> = files.iter().map(|(n, _)| n.to_ascii_lowercase()).collect();
    let mut shared = Vec::new();
    shaderpack::read_pack(&layout.shared_list(), Dest::Memory(&mut shared))?;
    for (name, data) in shared {
        if names.insert(name.to_ascii_lowercase()) {
            files.push((name, data));
        }
    }
    let bytes = shaderpack::write_pack(&files);
    let path = layout.merged_list();
    if std::fs::read(&path).ok().as_deref() != Some(&bytes[..]) {
        store::write_atomic(&path, &bytes).map_err(|e| e.message)?;
    }
    shaderpack::open_list(&path).ok_or_else(|| "the merged list cannot be read".into())
}

// ---------- Download ----------

fn say(app: &AppHandle, key: &'static str, english: String, reason: &str) {
    log(app, Msg::new(key, english).with("reason", Msg::raw(reason)));
}

/// Fetches the server's list when it is newer than the one kept, and keeps it once every check
/// passed. PLAY waits only while a newer list downloads.
pub fn check(app: &AppHandle) {
    let Some(key) = public_key() else { return };
    let state = app.state::<AppState>();
    let layout = &state.layout;
    let bundled = shaderpack::open_list(&layout.shader_list);
    let Some(format) = wanted_format(layout, bundled.as_ref()) else { return };
    if drop_stale(app, &format) {
        state.shaders.reload();
    }
    let server = store::load_settings(&layout.settings_json()).server();
    let manifest = match fetch_manifest(&server, &format) {
        Ok(Some(m)) => m,
        Ok(None) => return,
        Err(why) => return say(app, "log.event.shaderListUnavailable", format!("Shaders: the shared list could not be checked: {why}"), &why),
    };
    let from = vault::server_key(&server);
    if let Some(kept) = store::load_launcher(&layout.launcher_json()).shared_shader_list {
        let same_server = kept.server == from && kept.manifest.format == format;
        if kept.manifest.id == manifest.id || (same_server && manifest.revision <= kept.manifest.revision) {
            return;
        }
    }
    state.shaders.set_downloading(app, true);
    let result = download(&server, &manifest, &format, &key, &layout.shared_list().with_extension("download"));
    state.shaders.wait_until_stopped(shaderpack::PREPARE_CAP);
    let kept = result.and_then(|bytes| {
        store::write_atomic(&layout.shared_list(), &bytes).map_err(|e| e.message)?;
        let _g = state.files.lock().unwrap();
        let path = layout.launcher_json();
        let mut file = store::load_launcher(&path);
        file.shared_shader_list = Some(SharedRecord { server: from, manifest: manifest.clone() });
        store::save_launcher(&path, &file).map_err(|e| e.message)
    });
    match kept {
        Ok(()) => log(
            app,
            Msg::new(
                "log.event.shaderListDownloaded",
                format!("Shaders: shared list revision {} downloaded ({} pipelines)", manifest.revision, manifest.pipelines),
            )
            .with("revision", manifest.revision)
            .with("count", manifest.pipelines),
        ),
        Err(why) => say(app, "log.event.shaderListRejected", format!("Shaders: the shared list was rejected: {why}"), &why),
    }
    state.shaders.reload();
    state.shaders.set_downloading(app, false);
    shaders::start_if_due(app);
}

/// Deletes the kept shared list and the merged list when they are of another cache format than
/// `format` (an emulator of a newer format reads neither), and the merged list when no shared
/// list is kept. Whether something was deleted.
fn drop_stale(app: &AppHandle, format: &str) -> bool {
    let state = app.state::<AppState>();
    let layout = &state.layout;
    let dropped = {
        let _g = state.files.lock().unwrap();
        let path = layout.launcher_json();
        let mut file = store::load_launcher(&path);
        stale_files(layout, &mut file, format) && store::save_launcher(&path, &file).is_ok()
    };
    if dropped {
        log(app, Msg::new("log.event.shaderListDropped", format!("Shaders: the shared list kept was of another cache format and was deleted (now {format})")).with("format", format));
    }
    dropped
}

/// `drop_stale` without the application: removes the files, clears the record in `file`, and
/// says whether the record changed. The merged list goes when its format is not `format` or no
/// shared list is kept.
fn stale_files(layout: &Layout, file: &mut LauncherFile, format: &str) -> bool {
    let stale = file.shared_shader_list.as_ref().is_some_and(|r| r.manifest.format != format);
    if stale {
        let _ = std::fs::remove_file(layout.shared_list());
        file.shared_shader_list = None;
    }
    let merged = layout.merged_list();
    if merged.is_file()
        && (file.shared_shader_list.is_none() || shaderpack::open_list(&merged).and_then(|l| l.format).is_some_and(|f| f != format))
    {
        let _ = std::fs::remove_file(&merged);
    }
    stale
}

/// The list's bytes once its size, checksum, signature and container passed; `scratch` holds
/// them while the container is read.
fn download(server: &str, m: &Manifest, format: &str, key: &str, scratch: &Path) -> Result<Vec<u8>, String> {
    if m.size > MAX_LIST {
        return Err("it is too large".into());
    }
    let r = http(server, "GET", &list_path(TITLE_ID, format, &format!("{}.fzhpack", m.id)), &[], &[], DOWNLOAD_TIMEOUT, m.size as usize)?;
    if r.status != 200 {
        return Err(format!("the server answered HTTP {}", r.status));
    }
    verify(&r.body, m, TITLE_ID, format, key)?;
    store::write_atomic(scratch, &r.body).map_err(|e| e.message)?;
    let checked = check_container(scratch, m);
    let _ = std::fs::remove_file(scratch);
    checked.map(|_| r.body)
}

// ---------- Sending ----------

/// What this PC sent to each server: `"<name>:<first 16 hex of the SHA-256>"` per file, in
/// `<data>\shaders\sent.json`, and when to try again after a failure.
#[derive(Debug, Default, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", default)]
struct Sent {
    servers: BTreeMap<String, SentTo>,
}

#[derive(Debug, Default, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", default)]
struct SentTo {
    format: String,
    entries: BTreeSet<String>,
    failures: u32,
    retry_at: u64,
}

fn entry_id(name: &str, data: &[u8]) -> String {
    format!("{name}:{}", &sha256_hex(data)[..16])
}

/// The metas a key names: the compute pipeline's one, or a graphics pipeline's non-zero stage
/// hashes (the key's first six u64 after its version and kind). None for what is not a key.
fn key_refs(name: &str, data: &[u8], key_version: u32) -> Option<Vec<String>> {
    let hash = name.strip_suffix(".key")?;
    let (compute, hex) = match hash.split_once("_0x") {
        Some(("c", h)) => (true, h),
        Some(("g", h)) => (false, h),
        _ => return None,
    };
    let word = |i: usize| u32::from_le_bytes(data[i..i + 4].try_into().unwrap());
    let quad = |i: usize| u64::from_le_bytes(data[i..i + 8].try_into().unwrap());
    if hex.len() != 16 || data.len() < 16 || word(0) != key_version || word(4) != u32::from(compute) {
        return None;
    }
    if compute {
        return (data.len() == 16 && format!("{:016x}", quad(8)) == hex).then(|| vec![format!("0x{hex}.meta")]);
    }
    if data.len() < 56 {
        return None;
    }
    let refs: Vec<String> = (0..6).map(|i| quad(8 + i * 8)).filter(|&h| h != 0).map(|h| format!("0x{h:016x}.meta")).collect();
    (!refs.is_empty()).then_some(refs)
}

fn meta_ok(name: &str, data: &[u8], versions: (u32, u32)) -> bool {
    let word = |i: usize| u32::from_le_bytes(data[i..i + 4].try_into().unwrap());
    data.len() >= 16 && (word(0), word(4)) == versions && format!("0x{:016x}.meta", u64::from_le_bytes(data[8..16].try_into().unwrap())) == name
}

/// The file names of the lists the launcher has: the bundled one and the shared one. By name: a
/// pipeline the emulator merged from a list is saved again with other bytes in places (pointer
/// fields it clears), and is no news for the server.
fn known_names(layout: &Layout) -> HashSet<String> {
    let mut known = HashSet::new();
    for path in [layout.shader_list.clone(), layout.shared_list()] {
        let mut files = Vec::new();
        if shaderpack::read_pack(&path, Dest::Memory(&mut files)).is_ok() {
            known.extend(files.into_iter().map(|(n, _)| n));
        }
    }
    known
}

/// The pipelines of `cache` that no list names and this PC did not send, each with every meta it
/// names that this PC did not send yet, cut into batches the server takes.
fn batches(cache: &Path, format: &str, known: &HashSet<String>, sent: &BTreeSet<String>) -> Vec<Vec<(String, Vec<u8>)>> {
    let mut parts = format.split('.').map(|p| p.parse::<u32>().ok());
    let (Some(Some(binary)), Some(Some(meta)), Some(Some(key))) = (parts.next(), parts.next(), parts.next()) else { return Vec::new() };
    let mut keys: Vec<String> = std::fs::read_dir(cache)
        .map(|d| d.flatten().map(|e| e.file_name().to_string_lossy().to_string()).filter(|n| n.ends_with(".key")).collect())
        .unwrap_or_default();
    keys.sort();
    let read = |name: &str| std::fs::read(cache.join(name)).ok().filter(|d| d.len() <= MAX_FILE);
    let mut taken: HashSet<String> = HashSet::new();
    let (mut out, mut batch, mut size) = (Vec::new(), Vec::new(), 0usize);
    for name in keys {
        let Some(data) = read(&name) else { continue };
        let id = entry_id(&name, &data);
        if known.contains(&name) || sent.contains(&id) {
            continue;
        }
        let Some(refs) = key_refs(&name, &data, key) else { continue };
        let mut group = vec![(name, data)];
        let mut complete = true;
        for m in refs {
            match read(&m).filter(|d| meta_ok(&m, d, (meta, binary))) {
                Some(d) => {
                    let id = entry_id(&m, &d);
                    if !sent.contains(&id) && !taken.contains(&id) && !group.iter().any(|(n, _)| *n == m) {
                        group.push((m, d));
                    }
                }
                None => complete = false,
            }
        }
        if !complete {
            continue;
        }
        let group_size: usize = group.iter().map(|(_, d)| d.len()).sum();
        if !batch.is_empty() && (batch.len() + group.len() > BATCH_FILES || size + group_size > BATCH_BYTES) {
            out.push(std::mem::take(&mut batch));
            size = 0;
        }
        taken.extend(group.iter().map(|(n, d)| entry_id(n, d)));
        size += group_size;
        batch.extend(group);
    }
    if !batch.is_empty() {
        out.push(batch);
    }
    out
}

fn load_sent(layout: &Layout) -> Sent {
    std::fs::read(layout.sent_json()).ok().and_then(|b| serde_json::from_slice(&b).ok()).unwrap_or_default()
}

fn save_sent(layout: &Layout, sent: &Sent) {
    if let Ok(bytes) = serde_json::to_vec(sent) {
        let _ = store::write_atomic(&layout.sent_json(), &bytes);
    }
}

/// Nothing else runs: no game, no emulator, no warm-up, preparation or installation.
fn idle(state: &AppState) -> bool {
    !state.shaders.is_active()
        && !state.shaders.is_downloading()
        && !state.warmup.is_active()
        && !state.install.is_running()
        && !state.busy.load(Ordering::SeqCst)
        && !commands::own_game_running(state)
        && !game::any_emulator_running()
}

fn backoff(to: &mut SentTo) {
    to.failures += 1;
    to.retry_at = now() + (FIRST_BACKOFF << (to.failures - 1).min(10)).min(MAX_BACKOFF);
}

/// The server's reason for a refusal, or its status.
fn refusal(r: &Reply) -> String {
    serde_json::from_slice::<serde_json::Value>(&r.body)
        .ok()
        .and_then(|v| v["message"].as_str().map(|m| m.chars().take(200).collect()))
        .unwrap_or_else(|| format!("HTTP {}", r.status))
}

/// Sends what the cache has that no list has, when signed in and nothing else runs. Never shown
/// but in the log; a failure waits 15 minutes, then twice as long each time, up to a day.
/// Returns false when it should be tried again once things are idle.
pub fn upload(app: &AppHandle) -> bool {
    let formats = upload_formats();
    let state = app.state::<AppState>();
    let layout = &state.layout;
    let env = crate::env(app);
    if formats.is_empty() || !state.account.is_signed_in(&env) {
        return true;
    }
    if !idle(&state) {
        return false;
    }
    let cache = layout.shader_cache();
    let Some(format) = cache_format(&cache).filter(|f| formats.contains(f)) else { return true };
    let server = store::load_settings(&layout.settings_json()).server();
    let mut sent = load_sent(layout);
    let to = sent.servers.entry(vault::server_key(&server)).or_default();
    if to.format != format {
        *to = SentTo { format: format.clone(), ..SentTo::default() };
    }
    if to.retry_at > now() {
        return true;
    }
    let batches = batches(&cache, &format, &known_names(layout), &to.entries);
    if batches.is_empty() {
        return true;
    }
    let token = match state.account.token(&env) {
        Ok(t) => t,
        Err(e) => {
            say(app, "log.event.shaderListNotSent", format!("Shaders: entries for the shared list not sent: {}", e.message), &e.message);
            backoff(to);
            save_sent(layout, &sent);
            return true;
        }
    };
    for batch in batches.into_iter().take(BATCHES_PER_ROUND) {
        let files: Vec<(String, Vec<u8>)> = std::iter::once((PROFILE.to_string(), Vec::new())).chain(batch.iter().cloned()).collect();
        let body = shaderpack::write_pack(&files);
        if body.len() > MAX_BODY {
            break;
        }
        let headers = [("Authorization", format!("Bearer {token}")), ("Content-Type", "application/octet-stream".to_string())];
        match http(&server, "POST", &list_path(TITLE_ID, &format, "entries"), &headers, &body, SEND_TIMEOUT, MAX_REPLY) {
            Ok(r) if r.status == 200 => {
                to.entries.extend(batch.iter().map(|(n, d)| entry_id(n, d)));
                to.failures = 0;
                log(
                    app,
                    Msg::new("log.event.shaderListSent", format!("Shaders: sent {} new entries to the shared list ({} bytes)", batch.len(), body.len()))
                        .with("count", batch.len())
                        .with("size", error::bytes(body.len() as u64)),
                );
            }
            Ok(r) if r.status == 404 => {
                to.retry_at = now() + MAX_BACKOFF;
                break;
            }
            Ok(r) => {
                let why = refusal(&r);
                say(app, "log.event.shaderListRefused", format!("Shaders: the server refused the entries for the shared list: {why}"), &why);
                backoff(to);
                break;
            }
            Err(why) => {
                say(app, "log.event.shaderListNotSent", format!("Shaders: entries for the shared list not sent: {why}"), &why);
                backoff(to);
                break;
            }
        }
    }
    save_sent(layout, &sent);
    true
}

// ---------- When ----------

#[derive(Default)]
struct Wanted {
    check: bool,
    upload: bool,
}

/// The thread that checks for a list and sends entries, woken at start, after a sign-in or a
/// change of server (check), and when the game closed (send).
#[derive(Default)]
pub struct SharedList {
    wanted: Mutex<Wanted>,
    wake: Condvar,
}

const IDLE_RETRY: Duration = Duration::from_secs(30);

impl SharedList {
    fn want(&self, f: impl FnOnce(&mut Wanted)) {
        f(&mut self.wanted.lock().unwrap());
        self.wake.notify_all();
    }

    pub fn want_check(&self) {
        self.want(|w| w.check = true);
    }

    pub fn want_upload(&self) {
        self.want(|w| w.upload = true);
    }
}

pub fn start(app: AppHandle) {
    let state = app.state::<AppState>();
    state.shared.want(|w| {
        w.check = true;
        w.upload = true;
    });
    std::thread::spawn(move || loop {
        let state = app.state::<AppState>();
        let (check, upload) = {
            let guard = state.shared.wanted.lock().unwrap();
            let (mut w, _) = state.shared.wake.wait_timeout_while(guard, IDLE_RETRY, |w| !w.check && !w.upload).unwrap();
            let taken = (w.check, w.upload);
            w.check = false;
            w.upload = false;
            taken
        };
        if check {
            self::check(&app);
        }
        if upload && !self::upload(&app) {
            std::thread::sleep(IDLE_RETRY);
            state.shared.want(|w| w.upload = true);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::net::TcpListener;
    use std::path::{Path, PathBuf};

    fn temp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("fzh-sharedlist-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    // Of the cache format of the signed fixtures (tests/fixtures/sharedlist), 7.6.3.
    fn meta(hash: u64, fill: u8) -> (String, Vec<u8>) {
        let mut d = vec![fill; 64];
        d[..4].copy_from_slice(&6u32.to_le_bytes());
        d[4..8].copy_from_slice(&7u32.to_le_bytes());
        d[8..16].copy_from_slice(&hash.to_le_bytes());
        (format!("0x{hash:016x}.meta"), d)
    }

    fn graphics(hash: u64, stages: &[u64]) -> (String, Vec<u8>) {
        let mut d = vec![0u8; 96];
        d[..4].copy_from_slice(&3u32.to_le_bytes());
        for (i, s) in stages.iter().enumerate() {
            d[8 + i * 8..16 + i * 8].copy_from_slice(&s.to_le_bytes());
        }
        (format!("g_0x{hash:016x}.key"), d)
    }

    #[test]
    fn keys_name_their_metas() {
        let (name, data) = graphics(0xab, &[0x11, 0, 0, 0x22]);
        assert_eq!(key_refs(&name, &data, 3), Some(vec!["0x0000000000000011.meta".into(), "0x0000000000000022.meta".into()]));
        assert_eq!(key_refs(&name, &data, 4), None);
        assert_eq!(key_refs(&name, &data[..40], 3), None);
        let mut c = vec![0u8; 16];
        c[..4].copy_from_slice(&3u32.to_le_bytes());
        c[4..8].copy_from_slice(&1u32.to_le_bytes());
        c[8..16].copy_from_slice(&0x33u64.to_le_bytes());
        assert_eq!(key_refs("c_0x0000000000000033.key", &c, 3), Some(vec!["0x0000000000000033.meta".into()]));
        assert_eq!(key_refs("c_0x0000000000000034.key", &c, 3), None);
        assert_eq!(key_refs("x.meta", &c, 3), None);
        let (m, d) = meta(0x11, 1);
        assert!(meta_ok(&m, &d, (6, 7)) && !meta_ok(&m, &d, (6, 8)) && !meta_ok("0x0000000000000012.meta", &d, (6, 7)));
    }

    #[test]
    fn batches_hold_new_pipelines_with_their_metas() {
        let dir = temp("batches");
        let (m1, m2, m3) = (meta(0x11, 1), meta(0x22, 2), meta(0x33, 3));
        let (k1, k2, k3) = (graphics(0xa1, &[0x11, 0x22]), graphics(0xa2, &[0x22, 0x33]), graphics(0xa3, &[0x44]));
        for (n, d) in [&m1, &m2, &m3, &k1, &k2, &k3] {
            std::fs::write(dir.join(n), d).unwrap();
        }
        std::fs::write(dir.join("0x0000000000000011_0.spv"), b"code").unwrap();
        std::fs::write(dir.join("profile.bin"), b"gpu").unwrap();
        let none = HashSet::new();
        let all = batches(&dir, "7.6.3", &none, &BTreeSet::new());
        let names: Vec<&str> = all[0].iter().map(|(n, _)| n.as_str()).collect();
        // k3 names a meta the cache does not have: it is left out.
        assert_eq!(names, [&k1.0, &m1.0, &m2.0, &k2.0, &m3.0].map(String::as_str));
        assert!(all.iter().flatten().all(|(n, _)| !n.ends_with(".spv") && n != PROFILE));
        let known: HashSet<String> = [k1.0.clone()].into();
        let sent: BTreeSet<String> = [entry_id(&m2.0, &m2.1)].into();
        let rest = batches(&dir, "7.6.3", &known, &sent);
        assert_eq!(rest[0].iter().map(|(n, _)| n.as_str()).collect::<Vec<_>>(), [&k2.0, &m3.0].map(String::as_str));
        assert!(batches(&dir, "7.6.4", &none, &BTreeSet::new()).is_empty());
        assert_eq!(cache_format(&dir).as_deref(), Some("7.6.3"));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn only_the_canonical_format_is_sent() {
        assert_eq!(UPLOAD_FORMATS, ["9.10.7"]);
        assert!(!upload_formats().iter().any(|f| f == "7.6.3" || f == "7.7.4"));
    }

    #[test]
    fn lists_of_another_format_are_deleted() {
        let root = temp("stale");
        let none = PathBuf::new();
        let layout = Layout { data: root.join("data"), emulator: none.clone(), patches: none.clone(), licences: none.clone(), warmup_script: none, shader_list: root.join("bundled.fzhpack") };
        std::fs::create_dir_all(layout.shared_list().parent().unwrap()).unwrap();
        std::fs::copy(fixture("list.fzhpack"), layout.shared_list()).unwrap();
        std::fs::copy(fixture("list.fzhpack"), layout.merged_list()).unwrap();
        let record = SharedRecord { server: "x:1".into(), manifest: manifest("list") };
        let mut file = LauncherFile { shared_shader_list: Some(record.clone()), ..Default::default() };
        assert!(!stale_files(&layout, &mut file, "7.6.3"));
        assert!(layout.shared_list().is_file() && layout.merged_list().is_file() && file.shared_shader_list.is_some());
        assert!(stale_files(&layout, &mut file, "9.10.7"));
        assert!(!layout.shared_list().exists() && !layout.merged_list().exists() && file.shared_shader_list.is_none());
        // A merged list left without a shared one goes too.
        std::fs::copy(fixture("list.fzhpack"), layout.merged_list()).unwrap();
        assert!(!stale_files(&layout, &mut file, "7.6.3"));
        assert!(!layout.merged_list().exists());
        let _ = std::fs::remove_dir_all(&root);
    }

    fn fixture(name: &str) -> PathBuf {
        Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/fixtures/sharedlist").join(name)
    }

    fn manifest(name: &str) -> Manifest {
        serde_json::from_slice(&std::fs::read(fixture(&format!("{name}.json"))).unwrap()).unwrap()
    }

    // The fixtures were signed by the server's own code (src/shaders/sign.js) with a throwaway key.
    #[test]
    fn a_list_passes_only_with_its_signature_and_a_code_free_container() {
        let key = std::fs::read_to_string(fixture("key.txt")).unwrap();
        let key = key.trim();
        let bytes = std::fs::read(fixture("list.fzhpack")).unwrap();
        let m = manifest("list");
        assert_eq!(verify(&bytes, &m, TITLE_ID, "7.6.3", key), Ok(()));
        assert_eq!(check_container(&fixture("list.fzhpack"), &m), Ok(()));

        let mut tampered = bytes.clone();
        tampered[20] ^= 1;
        assert!(verify(&tampered, &m, TITLE_ID, "7.6.3", key).unwrap_err().contains("checksum"));
        let forged = Manifest { sha256: sha256_hex(&tampered), id: sha256_hex(&tampered)[..16].to_string(), ..m.clone() };
        assert_eq!(verify(&tampered, &forged, TITLE_ID, "7.6.3", key).unwrap_err(), "its signature is not valid");
        let replayed = Manifest { revision: m.revision + 1, ..m.clone() };
        assert_eq!(verify(&bytes, &replayed, TITLE_ID, "7.6.3", key).unwrap_err(), "its signature is for another list");
        assert!(verify(&bytes, &m, TITLE_ID, "7.6.4", key).unwrap_err().contains("another game or cache format"));
        assert!(verify(&bytes, &m, "CUSA00001", "7.6.3", key).is_err());
        let other = "RWQAAAAAAAAAAMZtl1CfF8ngkM1ve2Kyzi3TQbwRSPNlUwCUtKbE6DCT";
        assert!(verify(&bytes, &m, TITLE_ID, "7.6.3", other).is_err());
        assert!(verify(&bytes, &Manifest { signature: "junk".into(), ..m.clone() }, TITLE_ID, "7.6.3", key).is_err());

        let code = manifest("code");
        let code_bytes = std::fs::read(fixture("code.fzhpack")).unwrap();
        assert_eq!(verify(&code_bytes, &code, TITLE_ID, "7.6.3", key), Ok(()));
        assert_eq!(check_container(&fixture("code.fzhpack"), &code).unwrap_err(), "it holds shader code");
        assert!(check_container(&fixture("list.fzhpack"), &Manifest { pipelines: 2, ..m }).is_err());
    }

    #[test]
    fn the_kept_list_is_merged_with_the_bundled_one() {
        let root = temp("merge");
        let none = PathBuf::new();
        let layout = Layout {
            data: root.join("data"),
            emulator: none.clone(),
            patches: none.clone(),
            licences: none.clone(),
            warmup_script: none,
            shader_list: root.join("bundled.fzhpack"),
        };
        let (k, m1, m2) = (graphics(0xb1, &[0x11, 0x33]), meta(0x11, 9), meta(0x33, 3));
        let bundled = vec![(PROFILE.to_string(), Vec::new()), k, m1, m2];
        std::fs::write(&layout.shader_list, shaderpack::write_pack(&bundled)).unwrap();
        std::fs::create_dir_all(layout.shared_list().parent().unwrap()).unwrap();
        std::fs::copy(fixture("list.fzhpack"), layout.shared_list()).unwrap();
        let record = SharedRecord { server: "x:1".into(), manifest: manifest("list") };
        let list = merge(&layout, shaderpack::open_list(&layout.shader_list).as_ref()).unwrap();
        let mut files = Vec::new();
        shaderpack::read_pack(&list.path, Dest::Memory(&mut files)).unwrap();
        let names: Vec<&str> = files.iter().map(|(n, _)| n.as_str()).collect();
        assert_eq!(names, ["profile.bin", "0x0000000000000011.meta", "0x0000000000000022.meta", "0x0000000000000033.meta", "g_0x00000000000000a1.key", "g_0x00000000000000b1.key"]);
        // The bundled list's bytes win.
        assert_eq!(files[1].1[20], 9);
        assert_eq!((list.pipelines, list.format.as_deref()), (2, Some("7.6.3")));
        let again = merge(&layout, shaderpack::open_list(&layout.shader_list).as_ref()).unwrap();
        assert_eq!(again.id, list.id);
        // Without a key to check it with, or with a record that does not match the file, the
        // kept list is not used.
        let file = LauncherFile { shared_shader_list: Some(record.clone()), ..Default::default() };
        if public_key().is_none() {
            assert_eq!(effective(&layout, &file).unwrap().id, shaderpack::open_list(&layout.shader_list).unwrap().id);
        }
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn replies_with_a_length_or_in_chunks() {
        let r = parse_reply(b"HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nabcdef").unwrap();
        assert_eq!(r, Reply { status: 200, body: b"abc".to_vec() });
        let r = parse_reply(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2;x\r\nde\r\n0\r\n\r\n").unwrap();
        assert_eq!(r.body, b"abcde");
        assert!(parse_reply(b"HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nabc").is_err());
        assert!(parse_reply(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nab").is_err());
        assert!(parse_reply(b"garbage").is_err());
    }

    #[test]
    fn a_silent_server_is_given_up_on() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let port = listener.local_addr().unwrap().port();
        let server = format!("ws://127.0.0.1:{port}");
        let hold = std::thread::spawn(move || {
            let (s, _) = listener.accept().unwrap();
            std::thread::sleep(Duration::from_millis(1500));
            drop(s);
        });
        let started = Instant::now();
        let e = http(&server, "GET", "/x", &[], &[], Duration::from_millis(500), 100).unwrap_err();
        assert!(e.contains("too long") && started.elapsed() < Duration::from_millis(1400), "{e}");
        hold.join().unwrap();
        assert_eq!(http("ws://127.0.0.1:1", "GET", "/x", &[], &[], Duration::from_millis(500), 100).unwrap_err(), "the server did not answer");
    }
}
