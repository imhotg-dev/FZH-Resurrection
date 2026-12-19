//! Launcher updates from the GitHub Releases of the project (`plugins.updater` in tauri.conf.json;
//! docs/releasing.md). The player checks, downloads, then restarts into the new version.

use crate::error::{BackendError, Msg, Res};
use crate::{commands, game, log, AppState};
use serde::Serialize;
use std::sync::Mutex;
use tauri::{AppHandle, Emitter, Manager};
use tauri_plugin_updater::{Update, UpdaterExt};

/// The `pubkey` in tauri.conf.json until the owner sets the real one: updates stay off.
pub const PUBKEY_PLACEHOLDER: &str = "UPDATER-PUBLIC-KEY-NOT-SET";

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct UpdateInfo {
    available: bool,
    current: String,
    latest: Option<String>,
    notes: Vec<NoteGroup>,
}

#[derive(Serialize, Debug, PartialEq)]
pub struct NoteGroup {
    heading: Option<String>,
    items: Vec<String>,
}

#[derive(Serialize, Clone)]
struct UpdateProgress {
    downloaded: u64,
    total: Option<u64>,
}

enum Stage {
    Idle,
    Found(Update),
    Downloading,
    Ready(Update, Vec<u8>),
}

pub struct Updates(Mutex<Stage>);

impl Default for Updates {
    fn default() -> Self {
        Updates(Mutex::new(Stage::Idle))
    }
}

pub fn configured(app: &AppHandle) -> bool {
    let key = app.config().plugins.0.get("updater").and_then(|u| u.get("pubkey")).and_then(|k| k.as_str());
    key.is_some_and(|k| !k.trim().is_empty() && k != PUBKEY_PLACEHOLDER)
}

/// The release notes as groups of list items (docs/releasing.md). When some lines start with "-"
/// or "*", the other non-empty lines are headings of the marked lines after them; otherwise every
/// line is an item of one group without a heading. Headings without items are dropped.
pub fn notes(body: Option<&str>) -> Vec<NoteGroup> {
    let lines: Vec<&str> = body.unwrap_or_default().lines().map(str::trim).filter(|l| !l.is_empty()).collect();
    let marked = |l: &str| l.starts_with(['-', '*']);
    let sectioned = lines.iter().any(|l| marked(l));
    let mut groups: Vec<NoteGroup> = Vec::new();
    for line in lines {
        if sectioned && !marked(line) {
            groups.push(NoteGroup { heading: Some(line.to_string()), items: Vec::new() });
            continue;
        }
        let item = line.trim_start_matches(['-', '*']).trim();
        if item.is_empty() {
            continue;
        }
        match groups.last_mut() {
            Some(group) => group.items.push(item.to_string()),
            None => groups.push(NoteGroup { heading: None, items: vec![item.to_string()] }),
        }
    }
    groups.retain(|g| !g.items.is_empty());
    groups
}

fn info(app: &AppHandle, update: Option<&Update>) -> UpdateInfo {
    UpdateInfo {
        available: update.is_some(),
        current: app.package_info().version.to_string(),
        latest: update.map(|u| u.version.clone()),
        notes: update.map(|u| notes(u.body.as_deref())).unwrap_or_default(),
    }
}

/// One step of an update that can fail: the log line that carries the updater's own reason, and
/// the plain message for the player.
struct Step {
    code: &'static str,
    what: &'static str,
    log_key: &'static str,
    key: &'static str,
    english: &'static str,
}

const CHECK: Step = Step {
    code: "server_unreachable",
    what: "Update check",
    log_key: "log.event.updateCheckFailed",
    key: "backend.update_check_failed",
    english: "Could not check for updates. You can keep playing; try again later.",
};
const DOWNLOAD: Step = Step {
    code: "server_unreachable",
    what: "Update download",
    log_key: "log.event.updateDownloadFailed",
    key: "backend.update_download_failed",
    english: "The update could not be downloaded or its signature did not match. Nothing was installed.",
};
const INSTALL: Step = Step {
    code: "io",
    what: "Update installation",
    log_key: "log.event.updateInstallFailed",
    key: "backend.update_install_failed",
    english: "The update could not be installed. The current version is still running.",
};

fn failure(app: &AppHandle, step: &Step, e: &tauri_plugin_updater::Error) -> BackendError {
    let reason = e.to_string();
    log(app, Msg::new(step.log_key, format!("{} failed: {reason}", step.what)).with("reason", reason));
    BackendError::new(step.code, step.key, step.english)
}

/// Updating replaces the emulator too, and the installer closes the launcher.
fn refuse_while_busy(app: &AppHandle) -> Res<()> {
    let state = app.state::<AppState>();
    if commands::own_game_running(&state) || game::any_emulator_running() {
        return Err(BackendError::new("game_running", "backend.update_game_running", "Close the game before updating the launcher."));
    }
    if state.warmup.is_active() {
        return Err(commands::warmup_running());
    }
    if state.install.is_running() {
        return Err(commands::installing());
    }
    if state.shaders.is_active() {
        return Err(crate::shaders::running());
    }
    Ok(())
}

pub async fn check(app: &AppHandle) -> Res<UpdateInfo> {
    if !configured(app) {
        let english = "Updates are off: this build has no update key.";
        log(app, Msg::new("log.event.updatesOff", english));
        return Err(BackendError::unsupported("backend.updates_off", english));
    }
    let state = app.state::<AppState>();
    let updates = &state.updates;
    {
        let stage = updates.0.lock().unwrap();
        match &*stage {
            Stage::Downloading => return Err(BackendError::new("busy", "backend.update_downloading", "The update is downloading.")),
            Stage::Ready(u, _) => return Ok(info(app, Some(u))),
            _ => {}
        }
    }
    let found = app.updater().map_err(|e| failure(app, &CHECK, &e))?;
    let found = found.check().await.map_err(|e| failure(app, &CHECK, &e))?;
    if let Some(u) = &found {
        log(app, Msg::new("log.event.updateFound", format!("Launcher {} available", u.version)).with("version", u.version.as_str()));
    }
    let result = info(app, found.as_ref());
    *updates.0.lock().unwrap() = found.map_or(Stage::Idle, Stage::Found);
    Ok(result)
}

pub async fn download(app: &AppHandle) -> Res<()> {
    refuse_while_busy(app)?;
    let state = app.state::<AppState>();
    let updates = &state.updates;
    let update = {
        let mut stage = updates.0.lock().unwrap();
        match std::mem::replace(&mut *stage, Stage::Downloading) {
            Stage::Found(u) => u,
            Stage::Ready(u, bytes) => {
                *stage = Stage::Ready(u, bytes);
                return Ok(());
            }
            other => {
                *stage = other;
                return Err(BackendError::new("invalid_input", "backend.update_none", "No update to download: check for updates first."));
            }
        }
    };
    let (mut downloaded, mut shown) = (0u64, 0u64);
    let result = update
        .download(
            |chunk, total| {
                downloaded += chunk as u64;
                // About one event per percent, or per MiB when the size is unknown.
                let step = total.map_or(1 << 20, |t| (t / 100).max(1));
                if downloaded - shown >= step || total == Some(downloaded) {
                    shown = downloaded;
                    let _ = app.emit("update-progress", UpdateProgress { downloaded, total });
                }
            },
            || {},
        )
        .await;
    let mut stage = updates.0.lock().unwrap();
    match result {
        Ok(bytes) => {
            log(app, Msg::new("log.event.updateDownloaded", format!("Launcher {} downloaded", update.version)).with("version", update.version.as_str()));
            *stage = Stage::Ready(update, bytes);
            Ok(())
        }
        Err(e) => {
            *stage = Stage::Found(update);
            Err(failure(app, &DOWNLOAD, &e))
        }
    }
}

/// Starts the installer of the downloaded update. On Windows the installer closes the launcher
/// and opens the new version when it ends.
pub fn install(app: &AppHandle) -> Res<()> {
    refuse_while_busy(app)?;
    let state = app.state::<AppState>();
    let mut stage = state.updates.0.lock().unwrap();
    let (update, bytes) = match std::mem::replace(&mut *stage, Stage::Idle) {
        Stage::Ready(u, b) => (u, b),
        other => {
            *stage = other;
            return Err(BackendError::new("invalid_input", "backend.update_not_ready", "The update is not downloaded yet."));
        }
    };
    log(app, Msg::new("log.event.updateInstalling", format!("Installing launcher {}", update.version)).with("version", update.version.as_str()));
    match update.install(&bytes) {
        Ok(()) => app.restart(),
        Err(e) => {
            let err = failure(app, &INSTALL, &e);
            *stage = Stage::Ready(update, bytes);
            Err(err)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn group(heading: Option<&str>, items: &[&str]) -> NoteGroup {
        NoteGroup { heading: heading.map(str::to_string), items: items.iter().map(|i| i.to_string()).collect() }
    }

    #[test]
    fn notes_without_markers_are_one_group_of_lines() {
        assert_eq!(notes(Some("Faster start\n\nFixed the relay\r\nPlain line \n")), [group(None, &["Faster start", "Fixed the relay", "Plain line"])]);
        assert!(notes(None).is_empty());
        assert!(notes(Some(" \n\n")).is_empty());
    }

    #[test]
    fn marked_lines_go_under_the_heading_before_them() {
        let body = "- Before any heading\n\nNew  \n- Faster start \r\n\n* Fixed the relay\n\t\nFixes\n-  Spaced  \n";
        assert_eq!(
            notes(Some(body)),
            [group(None, &["Before any heading"]), group(Some("New"), &["Faster start", "Fixed the relay"]), group(Some("Fixes"), &["Spaced"])]
        );
    }

    #[test]
    fn headings_without_items_are_dropped() {
        assert_eq!(notes(Some("New\n\nFixes\n- One fix\n\nKnown issues\n")), [group(Some("Fixes"), &["One fix"])]);
        assert_eq!(notes(Some("New\n-\nFixes\n- One fix")), [group(Some("Fixes"), &["One fix"])]);
    }

    #[test]
    fn the_0_7_0_notes_have_three_sections() {
        let body = "New\n\
            - Field of view: play with your own headset's field of view (now the default) or the original PlayStationVR one. Graphics > Image.\n\
            - Walk direction: walk where you look or where your weapon points. Controllers > Movement.\n\
            - Private matches now give XP and coins. The host needs this version.\n\
            - Players online are shown above PLAY button.\n\
            \n\
            Improvements\n\
            - Aim calibration down to the millimetre for more precision\n\
            - 120 Hz headsets now run the game at 120 fps.\n\
            - Tracers fly faster and end where the shot lands.\n\
            \n\
            Fixes\n\
            - The screen no longer flashes black on the first bullet impact of a map.\n\
            - Surfaces no longer turn black for a moment during a match.\n\
            - The nerve gas mine shows its own picture in the loadout.\n\
            - The emulator no longer crashes during long recording sessions (Dev testing only).\n";
        let groups = notes(Some(body));
        let shape: Vec<(Option<&str>, usize)> = groups.iter().map(|g| (g.heading.as_deref(), g.items.len())).collect();
        assert_eq!(shape, [(Some("New"), 4), (Some("Improvements"), 3), (Some("Fixes"), 4)]);
        assert_eq!(groups[0].items[2], "Private matches now give XP and coins. The host needs this version.");
        assert_eq!(groups[1].items[0], "Aim calibration down to the millimetre for more precision");
        assert_eq!(groups[2].items[3], "The emulator no longer crashes during long recording sessions (Dev testing only).");
    }

    #[test]
    fn note_groups_serialize_for_the_ui() {
        let json = serde_json::to_value(notes(Some("Plain line"))).unwrap();
        assert_eq!(json, serde_json::json!([{ "heading": null, "items": ["Plain line"] }]));
    }

    #[test]
    fn the_shipped_configuration_is_valid() {
        let conf: serde_json::Value = serde_json::from_str(include_str!("../tauri.conf.json")).unwrap();
        let updater = &conf["plugins"]["updater"];
        assert_eq!(updater["endpoints"], serde_json::json!(["https://github.com/lilium360/FZH-Resurrection/releases/latest/download/latest.json"]));
        assert!(updater["pubkey"].as_str().is_some_and(|k| !k.is_empty()));
        let parsed: tauri_plugin_updater::Config = serde_json::from_value(updater.clone()).unwrap();
        assert!(parsed.require_signed_version);
        assert_eq!(conf["bundle"]["createUpdaterArtifacts"], true);
    }
}
