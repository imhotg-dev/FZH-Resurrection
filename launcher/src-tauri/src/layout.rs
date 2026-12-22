//! Where everything lives. Writable data under the app data folder, read-only parts in the app resources.
//!
//! Development overrides (environment variables win over `<data>\dev.json`):
//! - `FZH_DATA_DIR`: the data folder instead of `%LOCALAPPDATA%\com.fzh-resurrection.launcher`.
//! - `FZH_EMULATOR` / `"emulator"`: a shadps4.exe outside the bundle.
//! - `FZH_PATCHES` / `"patches"`: a folder of emulator patch .xml files instead of the bundled ones.
//! - `FZH_WARMUP_SCRIPT`: the warm-up input script instead of the bundled `input\warmup.txt`.
//! - `FZH_SHADER_LIST`: the shader list instead of the bundled `shaders\CUSA11182.fzhpack`.
//!
//! Bundled resources (filled by `scripts/bundle-emulator.mjs`): `emulator\` (shadps4.exe, the Visual
//! C++ runtime DLLs it imports, `commit.txt`), `licences\`, `patches\`, `input\warmup.txt`, and
//! `shaders\CUSA11182.fzhpack` when the release has one (`shaderpack.rs`).

use serde::Deserialize;
use std::path::{Path, PathBuf};

pub const TITLE_ID: &str = "CUSA11182";
pub const MOD_PAK_NAME: &str = "zz-fzh-mod_P.pak";
/// The mod pak's name in earlier versions; the game loads every pak in the folder.
pub const LEGACY_MOD_PAK_NAME: &str = "zz-fzh-casa_P.pak";

#[derive(Debug, Clone)]
pub struct Layout {
    pub data: PathBuf,
    pub emulator: PathBuf,
    pub patches: PathBuf,
    pub licences: PathBuf,
    /// The input script the shader cache warm-up plays (`tools/input/warmup.txt`).
    pub warmup_script: PathBuf,
    /// The shader list merged into the cache before the first match (`shaderpack.rs`); may be missing.
    pub shader_list: PathBuf,
}

#[derive(Default, Deserialize)]
struct DevConfig {
    emulator: Option<PathBuf>,
    patches: Option<PathBuf>,
}

fn env_path(name: &str) -> Option<PathBuf> {
    std::env::var_os(name).filter(|v| !v.is_empty()).map(PathBuf::from)
}

/// The data folder as known before the application exists, for `single.rs`: `FZH_DATA_DIR`, else the
/// identifier's folder in `%LOCALAPPDATA%`, where Tauri puts the application's local data.
pub fn data_dir(identifier: &str) -> PathBuf {
    env_path("FZH_DATA_DIR").unwrap_or_else(|| env_path("LOCALAPPDATA").unwrap_or_default().join(identifier))
}

impl Layout {
    pub fn resolve(default_data: PathBuf, resources: Option<PathBuf>) -> Layout {
        let data = env_path("FZH_DATA_DIR").unwrap_or(default_data);
        let dev: DevConfig = std::fs::read(data.join("dev.json"))
            .ok()
            .and_then(|b| serde_json::from_slice(&b).ok())
            .unwrap_or_default();
        let resources = resources.unwrap_or_else(|| PathBuf::from("."));
        let emulator = env_path("FZH_EMULATOR")
            .or(dev.emulator)
            .unwrap_or_else(|| resources.join("emulator").join("shadps4.exe"));
        let patches = env_path("FZH_PATCHES").or(dev.patches).unwrap_or_else(|| resources.join("patches"));
        let licences = resources.join("licences");
        let warmup_script = env_path("FZH_WARMUP_SCRIPT").unwrap_or_else(|| resources.join("input").join("warmup.txt"));
        let shader_list = env_path("FZH_SHADER_LIST").unwrap_or_else(|| resources.join("shaders").join(format!("{TITLE_ID}.fzhpack")));
        Layout { data, emulator, patches, licences, warmup_script, shader_list }
    }

    pub fn logs_dir(&self) -> PathBuf {
        self.data.join("logs")
    }

    pub fn launcher_json(&self) -> PathBuf {
        self.data.join("launcher.json")
    }
    pub fn settings_json(&self) -> PathBuf {
        self.data.join("settings.json")
    }
    /// Files that tune the emulator's mods by hand (grip_shift.txt, dust.txt, ...), read only
    /// when present (`SHADPS4_VR_TUNING_DIR`). Never created by the launcher.
    pub fn tuning_dir(&self) -> PathBuf {
        self.data.join("tuning")
    }
    /// Launcher-only account preferences: last Online ID, avatar choice. Never the password.
    pub fn account_json(&self) -> PathBuf {
        self.data.join("account.json")
    }
    /// Which account each server was left with (`accounts.rs`). Never the password.
    pub fn accounts_json(&self) -> PathBuf {
        self.data.join("accounts.json")
    }
    /// The player's own avatar picture (256x256 PNG), when they chose one.
    pub fn avatar_png(&self) -> PathBuf {
        self.data.join("avatar.png")
    }
    pub fn users_json(&self) -> PathBuf {
        self.user_dir().join("users.json")
    }
    pub fn run_dir(&self) -> PathBuf {
        self.data.join("run")
    }
    /// "1" while the player appears offline to friends, else "0": the running game follows it
    /// (`SHADPS4_APPEAR_OFFLINE_FILE`).
    pub fn appear_offline_file(&self) -> PathBuf {
        self.run_dir().join("appear-offline.txt")
    }
    pub fn user_dir(&self) -> PathBuf {
        self.run_dir().join("user")
    }
    pub fn log_file(&self) -> PathBuf {
        self.user_dir().join("log").join("shad_log.txt")
    }
    pub fn shader_cache(&self) -> PathBuf {
        self.user_dir().join("cache").join(TITLE_ID)
    }
    /// The game's shaders the emulator translated in prepare mode (`shaderpack.rs`).
    pub fn shader_store(&self) -> PathBuf {
        crate::shaderpack::store_dir(&self.shader_cache())
    }
    /// The shared shader list as the server sent it (`sharedlist.rs`).
    pub fn shared_list(&self) -> PathBuf {
        self.data.join("shaders").join("shared.fzhpack")
    }
    /// The bundled list merged with the shared one: the list prepared when there is a shared one.
    pub fn merged_list(&self) -> PathBuf {
        self.data.join("shaders").join(format!("{TITLE_ID}.fzhpack"))
    }
    /// What this PC sent for the shared list, per server.
    pub fn sent_json(&self) -> PathBuf {
        self.data.join("shaders").join("sent.json")
    }
    pub fn game_root(&self) -> PathBuf {
        self.data.join("game")
    }
    /// Junction to the base dump; the emulator mounts it as /app0.
    pub fn game_dir(&self) -> PathBuf {
        self.game_root().join(TITLE_ID)
    }
    /// Junction to the update dump; the emulator overlays `<game>-UPDATE` on the game folder by itself.
    pub fn update_link(&self) -> PathBuf {
        self.game_root().join(format!("{TITLE_ID}-UPDATE"))
    }
    /// Real folder; the emulator overlays `<game>-mods` above both.
    pub fn mods_dir(&self) -> PathBuf {
        self.game_root().join(format!("{TITLE_ID}-mods"))
    }
    pub fn mod_pak(&self) -> PathBuf {
        self.mods_dir().join("firewall").join("content").join("paks").join(MOD_PAK_NAME)
    }
    pub fn legacy_mod_pak(&self) -> PathBuf {
        self.mod_pak().with_file_name(LEGACY_MOD_PAK_NAME)
    }
    pub fn eboot(&self) -> PathBuf {
        self.game_dir().join("eboot.bin")
    }
    pub fn emulator_commit(&self) -> String {
        let file = self.emulator.parent().map(|p| p.join("commit.txt"));
        file.and_then(|f| std::fs::read_to_string(f).ok())
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| "unknown".into())
    }
}

pub fn same_path(a: &Path, b: &Path) -> bool {
    match (std::fs::canonicalize(a), std::fs::canonicalize(b)) {
        (Ok(x), Ok(y)) => x == y,
        _ => a == b,
    }
}
