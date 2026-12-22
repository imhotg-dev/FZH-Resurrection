pub mod account;
mod accounts;
mod assetfix;
mod audio;
pub mod avatar;
mod backend_api;
mod clock;
mod commands;
mod dump;
pub mod error;
mod files;
pub mod game;
mod hardware;
mod icons;
pub mod install;
mod instance;
pub mod layout;
mod modpak;
mod nat;
mod pak;
pub mod pfs;
pub mod recovery;
mod report;
mod settings;
mod shaders;
pub mod shaderpack;
mod sharedlist;
mod sfo;
pub mod shadnet;
mod single;
mod store;
mod update;
pub mod users;
pub mod vault;
mod warmup;

use layout::Layout;
use serde::Serialize;
use std::io::Write;
use std::process::Child;
use std::sync::atomic::{AtomicBool, AtomicU64};
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, Manager};

pub struct Running {
    pub id: u64,
    pub child: Child,
}

pub struct AppState {
    pub layout: Layout,
    pub files: Mutex<()>,
    pub busy: AtomicBool,
    pub game: Arc<Mutex<Option<Running>>>,
    pub next_id: AtomicU64,
    pub account: account::Account,
    pub warmup: warmup::Warmup,
    pub install: install::Installer,
    pub updates: update::Updates,
    pub shaders: shaders::Shaders,
    pub shared: sharedlist::SharedList,
}

/// `line` is the English text (also written to launcher.log); `key` and `params` let the front end
/// translate it. Emulator output has no key and is shown as it is.
#[derive(Serialize, Clone)]
pub struct LogLine {
    pub time: String,
    pub line: String,
    #[serde(skip_serializing_if = "str::is_empty")]
    pub key: &'static str,
    #[serde(skip_serializing_if = "serde_json::Map::is_empty")]
    pub params: serde_json::Map<String, serde_json::Value>,
}

/// Emits a `log` event and appends the English line to `<data>\logs\launcher.log`.
pub fn log(app: &AppHandle, line: impl Into<error::Msg>) {
    let m: error::Msg = line.into();
    let entry = LogLine { time: clock::local_hms(), line: m.message, key: m.key, params: m.params };
    if let Some(state) = app.try_state::<AppState>() {
        let dir = state.layout.data.join("logs");
        if std::fs::create_dir_all(&dir).is_ok() {
            if let Ok(mut f) = std::fs::OpenOptions::new().create(true).append(true).open(dir.join("launcher.log")) {
                // One write per line: lines logged at once by two threads must not interleave.
                let _ = f.write_all(format!("{} {}\n", entry.time, entry.line).as_bytes());
            }
        }
    }
    let _ = app.emit("log", entry);
}

pub struct TauriEnv(pub AppHandle);

impl account::Env for TauriEnv {
    fn layout(&self) -> &Layout {
        &self.0.state::<AppState>().inner().layout
    }
    fn account(&self) -> &account::Account {
        &self.0.state::<AppState>().inner().account
    }
    fn emit(&self, event: &str, payload: serde_json::Value) {
        let _ = self.0.emit(event, payload);
    }
    fn log(&self, line: error::Msg) {
        log(&self.0, line);
    }
    fn client_version(&self) -> String {
        format!("FZH-Launcher v{}", self.0.package_info().version)
    }
    fn vault(&self) -> &dyn vault::Vault {
        &vault::System
    }
}

pub fn env(app: &AppHandle) -> account::EnvRef {
    Arc::new(TauriEnv(app.clone()))
}

/// Another start of the launcher on this data folder asked for the one that runs (`single.rs`).
fn show_window(app: &AppHandle) {
    if let Some(window) = app.get_webview_window("main") {
        let _ = window.unminimize();
        let _ = window.show();
        let _ = window.set_focus();
    }
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    let context = tauri::generate_context!();
    let Some(instance) = single::claim(&layout::data_dir(&context.config().identifier), single::HANDOVER) else { return };
    let wake = instance.wake();
    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .plugin(tauri_plugin_opener::init())
        .plugin(tauri_plugin_updater::Builder::new().build())
        .setup(|app| {
            let data = app.path().app_local_data_dir()?;
            let resources = app.path().resource_dir().ok();
            app.manage(AppState {
                layout: Layout::resolve(data, resources),
                files: Mutex::new(()),
                busy: AtomicBool::new(false),
                game: Arc::new(Mutex::new(None)),
                next_id: AtomicU64::new(1),
                account: account::Account::default(),
                warmup: warmup::Warmup::default(),
                install: install::Installer::default(),
                updates: update::Updates::default(),
                shaders: shaders::Shaders::default(),
                shared: sharedlist::SharedList::default(),
            });
            let state = app.state::<AppState>();
            let launcher_json = state.layout.launcher_json();
            let mut file = store::load_launcher(&launcher_json);
            if files::retire_old_update(&mut file) {
                let _ = store::save_launcher(&launcher_json, &file);
            }
            let session = env(app.handle());
            session.account().carry_over(&session, settings::default_server(), &settings::former_servers());
            account::Account::start_monitor(session);
            shaders::start_loop(app.handle().clone());
            sharedlist::start(app.handle().clone());
            let handle = app.handle().clone();
            wake.listen(move || show_window(&handle));
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            commands::get_app_info,
            commands::get_launcher_state,
            commands::set_setup_completed,
            commands::check_for_update,
            commands::download_update,
            commands::install_update,
            commands::open_link,
            commands::save_problem_report,
            commands::load_settings,
            commands::save_settings,
            commands::list_audio_devices,
            commands::get_game_files,
            commands::pick_folder,
            commands::select_game_folder,
            commands::reset_game_files,
            commands::prepare_game,
            commands::get_install_plan,
            commands::set_install_location,
            commands::install_game,
            commands::cancel_install,
            commands::delete_install,
            commands::get_game_state,
            commands::launch_game,
            commands::stop_game,
            commands::get_shader_cache,
            commands::start_shader_warmup,
            commands::cancel_shader_warmup,
            commands::regenerate_shaders,
            commands::get_shader_pack,
            commands::prepare_shaders,
            commands::get_account,
            commands::sign_in,
            commands::register_account,
            commands::sign_out,
            commands::update_profile,
            commands::upload_avatar,
            commands::set_recovery_email,
            commands::get_friends,
            commands::set_appear_offline,
            commands::send_friend_request,
            commands::accept_friend_request,
            commands::decline_friend_request,
            commands::remove_friend,
            commands::get_server_status,
            commands::get_relays,
            commands::get_nat_type,
            commands::get_hardware,
            commands::get_hosting,
            commands::start_hosting,
            commands::stop_hosting,
        ])
        .build(context)
        .expect("error while building the launcher")
        .run(|app, event| {
            if let tauri::RunEvent::Exit = event {
                if let Some(state) = app.try_state::<AppState>() {
                    state.warmup.cancel();
                    state.shaders.cancel();
                    // The worker removes the unpacked list once the emulator is gone.
                    state.shaders.wait_until_stopped(std::time::Duration::from_secs(5));
                }
            }
        });
}
