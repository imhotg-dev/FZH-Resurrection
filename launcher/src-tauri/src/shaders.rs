//! The "prepare shaders" step: the emulator in prepare mode translates every shader of the game
//! into the store next to the cache and, when the launcher has a shader list (the bundled one,
//! merged with the shared list when the server sent one: `sharedlist.rs`), merges it into the
//! cache first (`shaderpack.rs`). It is done once per list (or none) and game. It runs as the last
//! phase of preparing the game, by itself at launcher start for a game prepared earlier (and after
//! the shaders were regenerated or a new shared list arrived), and when Play is pressed while it is
//! pending. Play also waits while a newer shared list downloads.

use crate::commands::{self, LaunchMode};
use crate::error::{BackendError, Msg, Res};
use crate::game::{self, Owned};
use crate::layout::Layout;
use crate::shaderpack::{self, AppliedList, Ctx, List};
use crate::store::{self, LauncherFile};
use crate::{files, install, log, sharedlist, AppState};
use serde::Serialize;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;
use std::time::{Duration, Instant, UNIX_EPOCH};
use tauri::{AppHandle, Emitter, Manager};

const TICK: Duration = Duration::from_secs(10);
/// After this many failed attempts in a row the player may play without the shaders.
const MAX_FAILURES: u32 = 2;

#[derive(Debug, Clone, Serialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct ShaderPackState {
    /// `pending`, `downloading`, `preparing`, `ready` (every shader of the game translated, the
    /// list merged) or `failed`.
    status: &'static str,
    percent: u32,
    /// The pipelines the list names; null when the launcher has no usable list.
    pipelines: Option<u64>,
    /// Pipelines the preparation of this list for this game added; null when it was not merged.
    added: Option<u64>,
    reason: Option<Msg>,
    /// Play answers `shaders_pending` while this is true.
    blocks_play: bool,
    /// The bytes of the translated shaders on disk (`<cache>.prebuilt`).
    store_bytes: u64,
}

#[derive(Default)]
struct Inner {
    percent: u32,
    /// The list to merge (`sharedlist::effective`), read once and again after a download.
    list: Option<Option<List>>,
    /// Failed attempts in a row for `failed_for` (list and game) in this run.
    failures: u32,
    failed_for: String,
    reason: Option<Msg>,
    warned: bool,
}

#[derive(Default)]
pub struct Shaders {
    active: AtomicBool,
    /// A newer shared list is being downloaded.
    downloading: AtomicBool,
    cancel: AtomicBool,
    child: Mutex<Option<Owned>>,
    inner: Mutex<Inner>,
}

/// The game the shaders are prepared for: the folders and versions in use, the game pak they load
/// (so a reinstall counts as another game) and the emulator build.
fn game_identity(layout: &Layout, file: &LauncherFile) -> Option<String> {
    let (base, update) = install::effective(layout, file)?;
    let pak = files::source_pak(&base, &update);
    let stamp = std::fs::metadata(&pak)
        .map(|m| {
            let modified = m.modified().ok().and_then(|t| t.duration_since(UNIX_EPOCH).ok()).map_or(0, |d| d.as_secs());
            format!("{}:{modified}", m.len())
        })
        .unwrap_or_default();
    Some(format!("{}|{}|{}|{}|{stamp}|{}", base.path, base.version, update.path, update.version, layout.emulator_commit()))
}

/// The list the step merges: none without one or when it is damaged.
fn usable(list: Option<List>) -> Option<List> {
    list.filter(|l| l.problem.is_none())
}

fn list_id(list: Option<&List>) -> &str {
    list.map_or("", |l| l.id.as_str())
}

fn key(id: &str, game: &str) -> String {
    format!("{id}|{game}")
}

/// Whether the step should start now: after a preparation of the game whenever it holds Play
/// (also once more after a failure), by itself only while nothing was tried yet; never while a
/// shared list downloads.
fn due(st: &ShaderPackState, by_itself: bool) -> bool {
    st.blocks_play && if by_itself { st.status == "pending" } else { !matches!(st.status, "preparing" | "downloading") }
}

/// The status and whether it holds Play. Ready when the record is of this list (`id`, "" without
/// one) and game and the store on disk is whole.
fn status(active: bool, downloading: bool, id: &str, applied: Option<&AppliedList>, game: Option<&str>, store: bool, failures: u32) -> (&'static str, bool) {
    if downloading && !active {
        return ("downloading", true);
    }
    if active {
        return ("preparing", true);
    }
    let Some(game) = game else { return ("pending", false) };
    if store && applied.is_some_and(|a| a.prebuilt && a.id == id && a.game == game) {
        ("ready", false)
    } else if failures > 0 {
        ("failed", failures < MAX_FAILURES)
    } else {
        ("pending", true)
    }
}

impl Shaders {
    pub fn is_active(&self) -> bool {
        self.active.load(Ordering::SeqCst)
    }

    /// Kills the emulator of a preparation at once; the worker thread then cleans up.
    pub fn cancel(&self) {
        self.cancel.store(true, Ordering::SeqCst);
        if let Some(c) = self.child.lock().unwrap().as_mut() {
            c.kill();
        }
    }

    pub fn wait_until_stopped(&self, timeout: Duration) {
        let start = Instant::now();
        while self.is_active() && start.elapsed() < timeout {
            std::thread::sleep(Duration::from_millis(50));
        }
    }

    pub fn is_downloading(&self) -> bool {
        self.downloading.load(Ordering::SeqCst)
    }

    pub fn set_downloading(&self, app: &AppHandle, on: bool) {
        self.downloading.store(on, Ordering::SeqCst);
        emit(app);
    }

    /// The list is read again at its next use: a shared list arrived.
    pub fn reload(&self) {
        self.inner.lock().unwrap().list = None;
    }

    fn list(&self, layout: &Layout, file: &LauncherFile) -> Option<List> {
        let mut i = self.inner.lock().unwrap();
        i.list.get_or_insert_with(|| sharedlist::effective(layout, file)).clone()
    }

    /// The list, the game identity and the record of what was prepared, from `launcher.json`.
    fn facts(&self, layout: &Layout) -> (Option<List>, Option<String>, Option<AppliedList>) {
        let file = store::load_launcher(&layout.launcher_json());
        (self.list(layout, &file), game_identity(layout, &file), file.shader_list)
    }

    pub fn state(&self, layout: &Layout) -> ShaderPackState {
        let (list, game, applied) = self.facts(layout);
        let list = usable(list);
        let id = list_id(list.as_ref());
        let store = layout.shader_store();
        let active = self.is_active();
        let i = self.inner.lock().unwrap();
        let failures = match &game {
            Some(g) if i.failed_for == key(id, g) => i.failures,
            _ => 0,
        };
        let whole = shaderpack::store_complete(&store);
        let (status, blocks_play) = status(active, self.is_downloading(), id, applied.as_ref(), game.as_deref(), whole, failures);
        ShaderPackState {
            status,
            percent: if active { i.percent } else if status == "ready" { 100 } else { 0 },
            pipelines: list.as_ref().map(|l| l.pipelines),
            added: applied.filter(|_| status == "ready").and_then(|a| a.added),
            reason: if status == "failed" { i.reason.clone() } else { None },
            blocks_play,
            store_bytes: shaderpack::dir_size(&store),
        }
    }

    /// Whether Play may start: not while the step runs or it is pending, unless it failed
    /// `MAX_FAILURES` times in a row in this run.
    pub fn gate(&self, app: &AppHandle) -> Res<()> {
        let st = self.state(&app.state::<AppState>().layout);
        if st.blocks_play {
            return Err(pending());
        }
        let mut i = self.inner.lock().unwrap();
        if st.status == "failed" && !i.warned {
            i.warned = true;
            drop(i);
            log(app, Msg::new("log.event.shaderPackSkipped", "Shaders: preparation failed twice, playing without them"));
        }
        Ok(())
    }

    fn set(&self, f: impl FnOnce(&mut Inner)) {
        f(&mut self.inner.lock().unwrap());
    }

    /// After the cache and the store were removed: the step is done again. The caller holds no lock.
    pub fn forget(&self, app: &AppHandle) {
        let state = app.state::<AppState>();
        let layout = &state.layout;
        {
            let _g = state.files.lock().unwrap();
            let path = layout.launcher_json();
            let mut file = store::load_launcher(&path);
            if file.shader_list.take().is_some() {
                let _ = store::save_launcher(&path, &file);
            }
        }
        shaderpack::clean_import(&layout.shader_cache());
        self.set(|i| {
            i.failures = 0;
            i.failed_for.clear();
            i.reason = None;
            i.warned = false;
        });
    }
}

pub(crate) fn pending() -> BackendError {
    BackendError::new(
        "shaders_pending",
        "backend.shaders_pending",
        "The shaders are being prepared from your game files: you can play as soon as they are ready.",
    )
}

pub(crate) fn running() -> BackendError {
    BackendError::new("busy", "backend.shaders_running", "The shaders are being prepared. Wait for it to finish.")
}

pub(crate) fn emit(app: &AppHandle) {
    let state = app.state::<AppState>();
    let _ = app.emit("shader-pack", state.shaders.state(&state.layout));
}

/// Checks the preconditions and starts the step on its own thread (Play while the step is
/// pending, Retry, or the launcher by itself).
pub fn start(app: &AppHandle) -> Res<ShaderPackState> {
    let state = app.state::<AppState>();
    let s = &state.shaders;
    if s.is_active() || s.is_downloading() {
        return Ok(s.state(&state.layout));
    }
    preconditions(app, false)?;
    if s.active.swap(true, Ordering::SeqCst) {
        return Ok(s.state(&state.layout));
    }
    begin(app);
    let worker = app.clone();
    std::thread::spawn(move || run(worker));
    Ok(s.state(&state.layout))
}

/// The last phase of preparing the game (`prepare_game`, which holds `busy`): runs the step on
/// this thread when it holds Play. A failure shows in the state, never in the preparation.
pub fn after_prepare(app: &AppHandle) {
    let state = app.state::<AppState>();
    let s = &state.shaders;
    if !due(&s.state(&state.layout), false) {
        return;
    }
    if let Err(e) = preconditions(app, true) {
        log(app, Msg::new("log.event.shaderPackFailed", format!("Shaders: preparation failed: {}", e.message)).with("reason", e.msg()));
        return;
    }
    if s.active.swap(true, Ordering::SeqCst) {
        return;
    }
    begin(app);
    run(app.clone());
}

fn preconditions(app: &AppHandle, preparing_game: bool) -> Res<()> {
    let state = app.state::<AppState>();
    let layout = &state.layout;
    if state.shaders.is_downloading() {
        return Err(pending());
    }
    if state.warmup.is_active() {
        return Err(commands::warmup_running());
    }
    if state.install.is_running() {
        return Err(commands::installing());
    }
    if !preparing_game && state.busy.load(Ordering::SeqCst) {
        return Err(BackendError::new("busy", "backend.warmup_prep", "The launcher is preparing the game: try again in a moment."));
    }
    if !layout.emulator.is_file() {
        return Err(BackendError::new("not_found", "backend.emulator_missing", format!("The emulator is missing: {}", layout.emulator.display()))
            .with("path", layout.emulator.display().to_string()));
    }
    let file = store::load_launcher(&layout.launcher_json());
    if !files::is_prepared(layout, &file) {
        return Err(BackendError::new("game_not_ready", "backend.shaders_not_ready", "Prepare the game on the Game screen first."));
    }
    // Last: it starts tasklist.
    if commands::own_game_running(&state) || game::any_emulator_running() {
        return Err(BackendError::new("game_running", "backend.shaders_game", "Close the game first: the shaders are prepared while it is not running."));
    }
    Ok(())
}

fn begin(app: &AppHandle) {
    let s = &app.state::<AppState>().shaders;
    s.cancel.store(false, Ordering::SeqCst);
    s.set(|i| i.percent = 0);
    emit(app);
}

fn run(app: AppHandle) {
    let state = app.state::<AppState>();
    work(&app);
    state.shaders.active.store(false, Ordering::SeqCst);
    emit(&app);
    // What the cache box shows changes with the merge.
    crate::warmup::emit_state(&app);
}

fn work(app: &AppHandle) {
    let state = app.state::<AppState>();
    let s = &state.shaders;
    let layout = &state.layout;
    let (list, Some(game), applied) = s.facts(layout) else { return };
    if let Some(d) = list.as_ref().and_then(|l| l.problem.as_deref()) {
        log(
            app,
            Msg::new("log.event.shaderListDamaged", format!("Shaders: the shader list of this launcher is damaged and is left out: {d}")).with("reason", d),
        );
    }
    let list = usable(list);
    let id = list_id(list.as_ref()).to_string();
    let failed = |reason: Msg, refused: bool| {
        log(app, Msg::new("log.event.shaderPackFailed", format!("Shaders: preparation failed: {}", reason.message)).with("reason", reason.clone()));
        s.set(|i| {
            let k = key(&id, &game);
            if i.failed_for != k {
                i.failed_for = k;
                i.failures = 0;
            }
            i.failures = if refused { MAX_FAILURES } else { i.failures + 1 };
            i.reason = Some(reason);
        });
    };
    let store = layout.shader_store();
    // The emulator keeps a whole store it made for this game; anything else it builds or continues.
    let builds = !(shaderpack::store_complete(&store) && applied.as_ref().is_some_and(|a| a.prebuilt && a.game == game));
    if let Some(reason) = builds.then(|| shaderpack::space_problem(&store, install::free_space(&store))).flatten() {
        return failed(reason, true);
    }
    log(
        app,
        match &list {
            Some(l) => Msg::new("log.event.shaderPackStarted", format!("Shaders: preparing {} pipelines from the game files (list {})", l.pipelines, l.id))
                .with("count", l.pipelines)
                .with("id", l.id.as_str()),
            None => Msg::new("log.event.shaderStoreStarted", "Shaders: translating the game's shaders from the game files"),
        },
    );
    let (cache, log_file) = (layout.shader_cache(), layout.log_file());
    let mut spawn = || {
        commands::prepare_launch(app, LaunchMode::Prepare).map_err(|e| e.msg())?.spawn().map_err(|e| {
            Msg::new("backend.shaders_emulator_start", format!("The emulator could not start: {e}")).with("detail", e.to_string())
        })
    };
    let say = |m: Msg| log(app, m);
    let mut ctx = Ctx { cache: &cache, store: &store, log_file: &log_file, cancel: &s.cancel, child: &s.child, spawn: &mut spawn, log: &say };
    let mut progress = |pct: u32| {
        s.set(|i| i.percent = pct);
        emit(app);
    };
    match shaderpack::apply(&mut ctx, list.as_ref(), &mut progress) {
        Ok(added) => {
            let saved = {
                let _g = state.files.lock().unwrap();
                let path = layout.launcher_json();
                let mut file = store::load_launcher(&path);
                file.shader_list = Some(AppliedList { id: id.clone(), game: game.clone(), added, prebuilt: true });
                store::save_launcher(&path, &file)
            };
            match saved {
                Ok(()) => s.set(|i| {
                    i.failures = 0;
                    i.reason = None;
                    i.percent = 100;
                }),
                Err(e) => failed(e.msg(), false),
            }
        }
        Err(f) => failed(f.reason, f.refused),
    }
}

/// Starts the step when it is pending and nothing else runs.
pub fn start_if_due(app: &AppHandle) {
    let state = app.state::<AppState>();
    if state.shaders.is_active()
        || state.shaders.is_downloading()
        || state.warmup.is_active()
        || state.install.is_running()
        || state.busy.load(Ordering::SeqCst)
        || commands::own_game_running(&state)
    {
        return;
    }
    if due(&state.shaders.state(&state.layout), true) && preconditions(app, false).is_ok() {
        let _ = start(app);
    }
}

/// Removes what an interrupted preparation left and starts the thread that runs the step by
/// itself while the step is pending and nothing else runs.
pub fn start_loop(app: AppHandle) {
    shaderpack::clean_import(&app.state::<AppState>().layout.shader_cache());
    std::thread::spawn(move || loop {
        std::thread::sleep(TICK);
        start_if_due(&app);
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::dump::{DumpInfo, Source};
    use std::io::{Read, Write};
    use std::path::{Path, PathBuf};

    fn applied(id: &str, game: &str) -> AppliedList {
        AppliedList { id: id.into(), game: game.into(), added: Some(53), prebuilt: true }
    }

    #[test]
    fn the_status_and_the_play_gate() {
        let a = applied("aaaa", "g");
        assert_eq!(status(true, false, "aaaa", None, Some("g"), false, 0), ("preparing", true));
        assert_eq!(status(false, false, "aaaa", None, None, false, 0), ("pending", false));
        assert_eq!(status(false, false, "aaaa", None, Some("g"), false, 0), ("pending", true));
        assert_eq!(status(false, false, "aaaa", Some(&a), Some("g"), true, 0), ("ready", false));
        // Without a list the step runs all the same, for the store.
        assert_eq!(status(false, false, "", None, Some("g"), true, 0), ("pending", true));
        assert_eq!(status(false, false, "", Some(&applied("", "g")), Some("g"), true, 0), ("ready", false));
        // The store missing or not whole, another game, a new list, or a record of a launcher
        // before the store: done again.
        assert_eq!(status(false, false, "aaaa", Some(&a), Some("g"), false, 0), ("pending", true));
        assert_eq!(status(false, false, "aaaa", Some(&applied("aaaa", "h")), Some("g"), true, 0), ("pending", true));
        assert_eq!(status(false, false, "aaaa", Some(&applied("bbbb", "g")), Some("g"), true, 0), ("pending", true));
        assert_eq!(status(false, false, "", Some(&a), Some("g"), true, 0), ("pending", true));
        assert_eq!(status(false, false, "aaaa", Some(&AppliedList { prebuilt: false, ..a.clone() }), Some("g"), true, 0), ("pending", true));
        assert_eq!(status(false, false, "aaaa", None, Some("g"), false, 1), ("failed", true));
        assert_eq!(status(false, false, "aaaa", None, Some("g"), false, MAX_FAILURES), ("failed", false));
        assert_eq!(pending().code, "shaders_pending");
        // A newer shared list downloading holds Play, and the step waits for it.
        assert_eq!(status(false, true, "aaaa", Some(&a), Some("g"), true, 0), ("downloading", true));
        assert_eq!(status(true, true, "aaaa", None, Some("g"), false, 0), ("preparing", true));
        let st = ShaderPackState { status: "downloading", percent: 0, pipelines: None, added: None, reason: None, blocks_play: true, store_bytes: 0 };
        assert!(!due(&st, true) && !due(&st, false));
    }

    #[test]
    fn the_game_identity_follows_folders_versions_and_the_game_pak() {
        let root = std::env::temp_dir().join(format!("fzh-shaders-game-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let none = PathBuf::new();
        let layout = Layout { data: root.join("data"), emulator: none.clone(), patches: none.clone(), licences: none.clone(), warmup_script: none.clone(), shader_list: none };
        let dump = |dir: &str, version: &str| DumpInfo {
            path: root.join(dir).display().to_string(),
            title_id: "CUSA11182".into(),
            region: "EU".into(),
            version: version.into(),
            source: Source::Folder,
        };
        assert_eq!(game_identity(&layout, &LauncherFile::default()), None);
        let file = LauncherFile { base: Some(dump("a", "01.00")), update: Some(dump("a", "01.83")), ..Default::default() };
        let pak = crate::dump::game_pak(&root.join("a"));
        std::fs::create_dir_all(pak.parent().unwrap()).unwrap();
        std::fs::write(&pak, b"pak").unwrap();
        let first = game_identity(&layout, &file).unwrap();
        assert_eq!(game_identity(&layout, &file).unwrap(), first);
        std::fs::write(&pak, b"another pak").unwrap();
        let reinstalled = game_identity(&layout, &file).unwrap();
        assert_ne!(reinstalled, first);
        let other = LauncherFile { base: Some(dump("b", "01.00")), update: Some(dump("b", "01.83")), ..Default::default() };
        assert_ne!(game_identity(&layout, &other).unwrap(), reinstalled);
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn the_record_lives_in_launcher_json() {
        let root = std::env::temp_dir().join(format!("fzh-shaders-record-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let path = root.join("launcher.json");
        let mut file = store::load_launcher(&path);
        assert_eq!(file.shader_list, None);
        file.shader_list = Some(applied("6e5d1c1a9db2651b", "g"));
        store::save_launcher(&path, &file).unwrap();
        let text = std::fs::read_to_string(&path).unwrap();
        assert!(text.contains("\"shaderList\"") && text.contains("\"6e5d1c1a9db2651b\""), "{text}");
        assert_eq!(store::load_launcher(&path).shader_list, Some(applied("6e5d1c1a9db2651b", "g")));
        let _ = std::fs::remove_dir_all(&root);
    }

    fn whole_store(layout: &Layout) {
        let store = layout.shader_store();
        std::fs::create_dir_all(&store).unwrap();
        let mut index = b"FZHPBS01".to_vec();
        index.extend_from_slice(&[0u8; 8]);
        index.extend_from_slice(&1u32.to_le_bytes());
        index.extend_from_slice(&[0u8; 20]);
        std::fs::write(store.join("index.bin"), index).unwrap();
        std::fs::write(store.join("data.0.bin"), [0u8; 60]).unwrap();
    }

    #[test]
    fn a_game_waits_for_the_shaders_until_they_are_recorded_for_it() {
        let root = std::env::temp_dir().join(format!("fzh-shaders-flow-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let none = PathBuf::new();
        let fixture = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/fixtures/shaderpack/test.fzhpack");
        let layout = Layout {
            data: root.join("data"),
            emulator: none.clone(),
            patches: none.clone(),
            licences: none.clone(),
            warmup_script: none,
            shader_list: root.join("CUSA11182.fzhpack"),
        };
        std::fs::create_dir_all(&root).unwrap();
        std::fs::copy(&fixture, &layout.shader_list).unwrap();
        let dump = |version: &str| DumpInfo {
            path: root.join("game").display().to_string(),
            title_id: "CUSA11182".into(),
            region: "EU".into(),
            version: version.into(),
            source: Source::Folder,
        };
        let mut file = LauncherFile { base: Some(dump("01.00")), update: Some(dump("01.83")), ..Default::default() };
        store::save_launcher(&layout.launcher_json(), &file).unwrap();
        let s = Shaders::default();
        let st = s.state(&layout);
        assert_eq!((st.status, st.blocks_play, st.pipelines, st.store_bytes), ("pending", true, Some(1), 0));
        assert!(due(&st, true) && due(&st, false));

        // What `work` records once the emulator merged the list and made the store.
        let list = shaderpack::open_list(&layout.shader_list).unwrap();
        let game = game_identity(&layout, &file).unwrap();
        file.shader_list = Some(AppliedList { id: list.id.clone(), game: game.clone(), added: Some(1), prebuilt: true });
        store::save_launcher(&layout.launcher_json(), &file).unwrap();
        // Not without the store on disk.
        assert_eq!(s.state(&layout).status, "pending");
        whole_store(&layout);
        let st = s.state(&layout);
        assert_eq!((st.status, st.blocks_play, st.added, st.percent, st.store_bytes), ("ready", false, Some(1), 100, 100));
        assert!(!due(&st, true) && !due(&st, false));

        // One failure holds Play and is tried again after the next preparation, not by itself.
        s.set(|i| {
            i.failed_for = key(&list.id, "another game");
            i.failures = 1;
        });
        file.shader_list = None;
        store::save_launcher(&layout.launcher_json(), &file).unwrap();
        assert_eq!(s.state(&layout).status, "pending");
        s.set(|i| i.failed_for = key(&list.id, &game));
        let st = s.state(&layout);
        assert_eq!((st.status, st.blocks_play), ("failed", true));
        assert!(!due(&st, true) && due(&st, false));
        s.set(|i| i.failures = MAX_FAILURES);
        let st = s.state(&layout);
        assert_eq!((st.status, st.blocks_play), ("failed", false));
        assert!(!due(&st, false));

        // A new launcher with another list prepares it once more: the same files, other bytes.
        let mut plain = Vec::new();
        flate2::read::ZlibDecoder::new(std::fs::File::open(&fixture).unwrap()).read_to_end(&mut plain).unwrap();
        let mut z = flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::fast());
        z.write_all(&plain).unwrap();
        std::fs::write(&layout.shader_list, z.finish().unwrap()).unwrap();
        file.shader_list = Some(AppliedList { id: list.id.clone(), game: game.clone(), added: Some(1), prebuilt: true });
        store::save_launcher(&layout.launcher_json(), &file).unwrap();
        let st = Shaders::default().state(&layout);
        assert_eq!((st.status, st.blocks_play), ("pending", true));

        // A damaged list is left out: the step is done without it.
        std::fs::write(&layout.shader_list, b"damaged").unwrap();
        let st = Shaders::default().state(&layout);
        assert_eq!((st.status, st.blocks_play, st.pipelines, st.reason), ("pending", true, None, None));
        file.shader_list = Some(AppliedList { id: String::new(), game, added: None, prebuilt: true });
        store::save_launcher(&layout.launcher_json(), &file).unwrap();
        assert_eq!(Shaders::default().state(&layout).status, "ready");
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn without_a_list_the_store_is_still_prepared() {
        let root = std::env::temp_dir().join(format!("fzh-shaders-none-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let none = PathBuf::new();
        let layout = Layout {
            data: root.clone(),
            emulator: none.clone(),
            patches: none.clone(),
            licences: none.clone(),
            warmup_script: none,
            shader_list: root.join("shaders").join("CUSA11182.fzhpack"),
        };
        // No game yet: nothing to do.
        let st = Shaders::default().state(&layout);
        assert_eq!((st.status, st.blocks_play, st.pipelines), ("pending", false, None));
        let dump = |version: &str| DumpInfo {
            path: root.join("game").display().to_string(),
            title_id: "CUSA11182".into(),
            region: "EU".into(),
            version: version.into(),
            source: Source::Folder,
        };
        let mut file = LauncherFile { base: Some(dump("01.00")), update: Some(dump("01.83")), ..Default::default() };
        // A record of a launcher before the store, without the `prebuilt` field.
        let game = game_identity(&layout, &file).unwrap();
        file.shader_list = Some(serde_json::from_value(serde_json::json!({ "id": "", "game": game, "added": null })).unwrap());
        store::save_launcher(&layout.launcher_json(), &file).unwrap();
        whole_store(&layout);
        let st = Shaders::default().state(&layout);
        assert_eq!((st.status, st.blocks_play, st.pipelines), ("pending", true, None));
        let _ = std::fs::remove_dir_all(&root);
    }
}
