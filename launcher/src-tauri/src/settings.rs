use crate::error::{BackendError, Msg, Res};
use crate::instance::Server;
use serde::{Deserialize, Serialize};
use serde_json::{Map, Value};

pub const LOCAL_SERVER: &str = "127.0.0.1";

/// The server used when "private server" is off, fixed at build time by `FZH_DEFAULT_SERVER`.
pub fn default_server() -> &'static str {
    match option_env!("FZH_DEFAULT_SERVER") {
        Some(s) if Server::parse(s).is_some() => s,
        _ => LOCAL_SERVER,
    }
}

/// The addresses the community server had before it moved, fixed at build time by
/// `FZH_FORMER_SERVERS`: separated by commas, each without its relay part. An account kept for one
/// of them follows to `default_server()` (`Account::carry_over`).
pub fn former_servers() -> Vec<&'static str> {
    former_list(option_env!("FZH_FORMER_SERVERS").unwrap_or_default())
}

fn former_list(list: &str) -> Vec<&str> {
    list.split(',').map(str::trim).filter(|a| Server::services(a) == *a && Server::parse(a).is_some()).collect()
}

/// "community server" for the build-time default, else "private server <address>".
pub fn server_name(host: &str) -> Msg {
    if host == default_server() {
        Msg::new("server.official", "community server")
    } else {
        Msg::new("server.private", format!("private server {host}")).with("address", host)
    }
}

/// The launcher language on the first start: Italian when Windows shows Italian, else English.
pub fn system_language() -> &'static str {
    #[cfg(windows)]
    {
        let id = unsafe { windows_sys::Win32::Globalization::GetUserDefaultUILanguage() };
        if id & 0x3ff == 0x10 {
            return "it";
        }
    }
    "en"
}

pub const WARMUP_PLAYERS: u32 = 1;
pub const WARMUP_COUNTDOWN: u32 = 8;

const LAUNCHER_LANGUAGES: &[&str] = &["en", "it"];
const GAME_LANGUAGES: &[&str] =
    &["default", "it-IT", "en-US", "en-GB", "fr-FR", "de-DE", "es-ES", "pt-PT", "ru-RU", "pl-PL"];
/// The inputs of the headset's controllers a gamepad button can be bound to (the emulator's
/// `Input::HeadsetBindings`), or none.
const CONTROLLER_INPUTS: &[&str] =
    &["a", "b", "x", "y", "lgrip", "rgrip", "ltrigger", "rtrigger", "lstick", "rstick", "menu", "none"];
/// The input held while the right stick gives the directional buttons.
const DPAD_SHIFTS: &[&str] = &["rgrip", "lgrip", "menu", "rstick"];
/// The controller icons of the full VR mode's fixed controls in a match (the emulator's `FullVr`):
/// cross on A, interacting on the free (left) hand's grip, square on B, triangle on Y, R1 on X, the
/// equipment's L1 and L2 on the left grip, circle on the right stick pushed down, the death cam's
/// directions on the right stick, its d-pad down (the next objective's camera) on A, and the
/// tutorial's directions (the weapon's attachment up) on the right stick pushed alone. The menus' icons are added by
/// `icons_spec`: there the bindings play.
const FULL_VR_ICONS: &str =
    "cross=a,interact=lgrip,circle=rstickdown,square=b,triangle=y,l1=lgrip,r1=x,l2=lgrip,r2=rtrigger,l3=lstick,r3=rstick,options=menu,dpaddown=a,dpad=rstick;rstick";
/// The same with the gun in the left hand: every input is its twin on the other controller (X for A,
/// Y for B, the left grip and trigger for the right ones) and the sticks swap, the right one walking
/// and the left one turning; the menu button stays where it is.
const FULL_VR_ICONS_LEFT: &str =
    "cross=x,interact=rgrip,circle=lstickdown,square=y,triangle=b,l1=rgrip,r1=a,l2=rgrip,r2=ltrigger,l3=rstick,r3=lstick,options=menu,dpaddown=x,dpad=lstick;lstick";
/// The hand that holds the gun in the full VR mode.
const GUN_HANDS: &[&str] = &["right", "left"];
/// Where the left stick walks: where the weapon points, as the game has it, or where the head faces.
const WALK_DIRECTIONS: &[&str] = &["weapon", "head"];
/// Whose field of view the game draws: the host headset's own or a PlayStation VR's.
const FOV_SOURCES: &[&str] = &["headset", "psvr"];
const FRAME_RATES: &[&str] = &["60", "90", "120"];
const PIXEL_DENSITIES: &[&str] = &["0.5", "0.7", "0.85", "1.0", "1.2", "1.4", "1.6", "1.8", "2.0"];
const SHADOW_QUALITIES: &[&str] = &["0", "1", "2", "3", "4", "5"];
/// `r.Shadow.MaxResolution` and `r.Shadow.MaxCSMResolution`: the sharpness of shadow edges.
const SHADOW_RESOLUTIONS: &[&str] = &["512", "1024", "2048", "4096"];
/// `r.AmbientOcclusionLevels`: the soft darkening in corners and under objects (0 = off).
const AMBIENT_OCCLUSION_LEVELS: &[&str] = &["0", "1", "2", "3"];
/// `r.SSR.Quality`: reflections on floors, glass and water (0 = off).
const REFLECTION_QUALITIES: &[&str] = &["0", "1", "2", "3", "4"];
/// `r.DetailMode`: small props and effects marked as detail (0 low, 1 medium, 2 high).
const DETAIL_MODES: &[&str] = &["0", "1", "2"];
/// `r.Streaming.PoolSize` in MB: room for sharp textures.
const TEXTURE_POOLS: &[&str] = &["1000", "1200", "1500", "2000", "3000"];
/// The game's own particles (dust motes, smoke, sparks), turned up past the PS4's: more of them
/// spawned (`r.EmitterSpawnRateScale`) and their finer levels of detail kept (`r.ParticleLODBias`).
const EFFECTS: &[&str] = &["default", "high", "max"];
const ANISOTROPIC_FILTERS: &[&str] = &["4", "8", "16"];
// (No FXAA: measured on 2026-11-21, it leaves the edges as they are without it.)
const ANTIALIASING_MODES: &[&str] = &["none", "taa", "msaa"];

/// The game's own value of the settings that once offered "default": a setting at it writes
/// nothing to the pak (antialiasing aside: "none" is written, as it always was), and "default"
/// stored by an older launcher loads as it.
const GAME_PIXEL_DENSITY: &str = "1.0";
const GAME_SHADOW_QUALITY: &str = "3";
const GAME_SHADOW_RESOLUTION: &str = "2048";
const GAME_AMBIENT_OCCLUSION: &str = "0";
const GAME_REFLECTIONS: &str = "0";
const GAME_DETAIL_MODE: &str = "2";
const GAME_TEXTURE_POOL: &str = "1200";
const GAME_ANISOTROPY: &str = "4";
const GAME_ANTIALIASING: &str = "none";
const GAME_VALUES: &[(&str, &str)] = &[
    ("pixelDensity", GAME_PIXEL_DENSITY),
    ("shadowQuality", GAME_SHADOW_QUALITY),
    ("shadowResolution", GAME_SHADOW_RESOLUTION),
    ("ambientOcclusion", GAME_AMBIENT_OCCLUSION),
    ("reflections", GAME_REFLECTIONS),
    ("detailMode", GAME_DETAIL_MODE),
    ("texturePool", GAME_TEXTURE_POOL),
    ("anisotropicFiltering", GAME_ANISOTROPY),
    ("antialiasing", GAME_ANTIALIASING),
];

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", default)]
pub struct Settings {
    pub launcher_language: String,
    pub microphone: String,
    pub audio_output: String,
    pub game_language: String,
    /// A warm-up round: the input script plays an ordinary gamepad, not the Aim controller.
    #[serde(skip)]
    pub scripted_pad: bool,
    pub grip_right: f64,
    pub grip_up: f64,
    pub grip_forward: f64,
    /// Degrees, in the controller's own frame: muzzle up, muzzle to the right, clockwise seen from behind.
    pub grip_pitch: f64,
    pub grip_yaw: f64,
    pub grip_roll: f64,
    /// The input of the headset's controllers each gamepad button is bound to
    /// (`SHADPS4_XR_BINDINGS`).
    pub bind_cross: String,
    pub bind_circle: String,
    pub bind_square: String,
    pub bind_triangle: String,
    pub bind_l1: String,
    pub bind_r1: String,
    pub bind_l2: String,
    pub bind_r2: String,
    pub bind_l3: String,
    pub bind_r3: String,
    pub bind_options: String,
    /// The input held while the right stick gives the directional buttons
    /// (`SHADPS4_XR_DPAD_SHIFT`).
    pub dpad_shift: String,
    /// `SHADPS4_VR_MOVE_DIRECTION=head` for "head".
    pub walk_direction: String,
    pub frame_rate: String,
    pub async_shaders: bool,
    pub pixel_density: String,
    pub sharpness: f64,
    /// Percent, 100 for the picture as the game draws it (`SHADPS4_VR_BRIGHTNESS`).
    pub brightness: f64,
    /// `SHADPS4_VR_FOV_OF=headset` for "headset": `field_of_view` is then a share of it.
    pub fov_source: String,
    pub field_of_view: f64,
    pub shadow_quality: String,
    pub anisotropic_filtering: String,
    pub antialiasing: String,
    pub shadow_resolution: String,
    /// `r.Shadow.DistanceScale`: how far away shadows are drawn, 1 as the game has it.
    pub shadow_distance: f64,
    /// `r.ViewDistanceScale`: how far away objects are drawn, 1 as the game has it.
    pub view_distance: f64,
    pub ambient_occlusion: String,
    pub reflections: String,
    pub detail_mode: String,
    pub texture_pool: String,
    /// Particle effects: "default" (the game's), "high" or "max" (see `EFFECTS`).
    pub effects: String,
    /// `contatore_fps`: `--show-fps` on the emulator command line.
    pub fps_counter: bool,
    /// `diagnostica_fotogrammi`: `SHADPS4_FRAME_STATS=1`.
    pub frame_stats: bool,
    /// Mod: the optional game patch that removes the "face the camera" warning.
    pub mod_free_turn: bool,
    /// Mod: the other controller near the foregrip aims the weapon with both hands
    /// (`SHADPS4_VR_TWO_HAND=1`), for playing without the full VR mode, which has its own grip.
    pub mod_two_hand_aim: bool,
    /// Mod: in the full VR mode, two quick squeezes of the front grip keep the hand on it
    /// (`SHADPS4_VR_GRIP_LOCK=1`).
    pub mod_grip_double_lock: bool,
    /// Mod: in the full VR mode, night vision goggles on dark maps (`SHADPS4_VR_NIGHT_VISION=1`).
    pub mod_night_vision: bool,
    /// Mod: Prepper and Cargo played at night (`SHADPS4_VR_NIGHT_MAPS`).
    pub mod_night_prepper: bool,
    pub mod_night_cargo: bool,
    /// Mod: the very dark maps lighter and Docks darker (`SHADPS4_VR_MAP_BRIGHTNESS=1`).
    pub mod_map_brightness: bool,
    /// Mod: the game shows the headset controllers' buttons, as they are bound, where it shows
    /// PlayStation ones (`icons.rs`).
    pub mod_controller_icons: bool,
    /// Mod: the full VR mode (`SHADPS4_VR_FULL_MODE=1`, stored under its old name): the free left
    /// arm, reloading by hand, equipment taken from the body, the view raised when looking down and the fixed controls of
    /// the emulator's `FullVr` in place of the button map. Off: the game plays as it always has.
    pub mod_manual_reload: bool,
    /// The full VR mode's gun hand, "right" or "left" (`SHADPS4_XR_PAD_HAND`): with "left" the game
    /// plays left-handed and every control and place is mirrored. Without the mode the gun is in the
    /// right hand.
    pub gun_hand: String,
    /// Floating dust round the player (`SHADPS4_VR_DUST=1`).
    pub dust: bool,
    /// No film grain, colour fringing, depth of field or motion blur, and full character models
    /// at every distance (pak entries, see `engine_entries`).
    pub clean_picture: bool,
    /// Look for the original project's launcher updates (off: they would replace this build).
    pub check_updates: bool,
    /// Friends see the player as offline. Changed by `Account::set_appear_offline` alone.
    pub appear_offline: bool,
    pub use_private_server: bool,
    pub private_server: String,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            launcher_language: system_language().into(),
            microphone: "default".into(),
            audio_output: "default".into(),
            game_language: "default".into(),
            scripted_pad: false,
            grip_right: 0.0,
            grip_up: 0.07,
            grip_forward: 0.3,
            grip_pitch: 0.0,
            grip_yaw: 0.0,
            grip_roll: 0.0,
            bind_cross: "a".into(),
            bind_circle: "x".into(),
            bind_square: "b".into(),
            bind_triangle: "y".into(),
            bind_l1: "lgrip".into(),
            bind_r1: "rgrip".into(),
            bind_l2: "ltrigger".into(),
            bind_r2: "rtrigger".into(),
            bind_l3: "lstick".into(),
            bind_r3: "rstick".into(),
            bind_options: "menu".into(),
            dpad_shift: "rgrip".into(),
            walk_direction: "weapon".into(),
            frame_rate: "90".into(),
            async_shaders: true,
            pixel_density: GAME_PIXEL_DENSITY.into(),
            sharpness: 0.0,
            brightness: 100.0,
            fov_source: "headset".into(),
            field_of_view: 100.0,
            shadow_quality: GAME_SHADOW_QUALITY.into(),
            anisotropic_filtering: GAME_ANISOTROPY.into(),
            antialiasing: GAME_ANTIALIASING.into(),
            shadow_resolution: GAME_SHADOW_RESOLUTION.into(),
            shadow_distance: 1.0,
            view_distance: 1.0,
            ambient_occlusion: GAME_AMBIENT_OCCLUSION.into(),
            reflections: GAME_REFLECTIONS.into(),
            detail_mode: GAME_DETAIL_MODE.into(),
            texture_pool: GAME_TEXTURE_POOL.into(),
            effects: "default".into(),
            fps_counter: false,
            frame_stats: false,
            mod_free_turn: false,
            mod_two_hand_aim: false,
            mod_grip_double_lock: false,
            mod_night_vision: false,
            mod_night_prepper: false,
            mod_night_cargo: false,
            mod_map_brightness: false,
            mod_controller_icons: false,
            mod_manual_reload: false,
            gun_hand: "right".into(),
            dust: false,
            clean_picture: true,
            check_updates: true,
            appear_offline: false,
            use_private_server: false,
            private_server: String::new(),
        }
    }
}

/// `setting` is the key of the setting's label, e.g. "meta.frameRate.label".
fn bad_value(setting: &'static str, english: String) -> BackendError {
    BackendError::invalid("backend.invalid_setting", english).with("setting", Msg::new(setting, ""))
}

fn choice(setting: &'static str, name: &str, v: &str, allowed: &[&str]) -> Res<String> {
    if allowed.contains(&v) {
        Ok(v.to_string())
    } else {
        Err(bad_value(setting, format!("{name}: allowed values are {}.", allowed.join(", "))))
    }
}

fn range(setting: &'static str, name: &str, v: f64, min: f64, max: f64) -> Res<f64> {
    if v.is_finite() && v >= min - 1e-9 && v <= max + 1e-9 {
        Ok(v.clamp(min, max))
    } else {
        Err(bad_value(setting, format!("{name}: must be between {min} and {max}.")))
    }
}

fn device(setting: &'static str, name: &str, v: &str, special: &[&str]) -> Res<String> {
    let v = v.trim();
    if special.contains(&v) || (!v.is_empty() && v.len() <= 256 && !v.contains(['\r', '\n', '\0'])) {
        Ok(v.to_string())
    } else {
        Err(bad_value(setting, format!("{name}: not a valid device.")))
    }
}

pub fn valid_host(s: &str) -> bool {
    !s.is_empty() && s.len() <= 253 && s.bytes().all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b))
}

impl Settings {
    /// Validates every field and returns the normalized settings.
    pub fn normalized(&self) -> Res<Settings> {
        let private_server = self.private_server.trim().to_string();
        if !private_server.is_empty() && Server::parse(&private_server).is_none() {
            return Err(BackendError::invalid(
                "backend.invalid_server_address",
                "Private server: expected an IP address or a host name (letters, digits, dots, - and _), alone or followed by five ports (host:game:matching:webapi:backend:relay), then optionally /relayhost[:port] or a list of up to 8 different relays separated by commas without spaces (/relayA[:port],relayB[:port]).",
            ));
        }
        if self.use_private_server && private_server.is_empty() {
            return Err(BackendError::invalid("toast.emptyServer", "Enter the address of the private server."));
        }
        let fov = range("meta.fieldOfView.label", "Field of view", self.field_of_view, 50.0, 100.0)?;
        if fov.fract() != 0.0 {
            return Err(bad_value("meta.fieldOfView.label", "Field of view: must be a whole number.".into()));
        }
        Ok(Settings {
            launcher_language: choice("meta.launcherLanguage.label", "Launcher language", &self.launcher_language, LAUNCHER_LANGUAGES)?,
            microphone: device("meta.microphone.label", "Microphone", &self.microphone, &["off", "default"])?,
            audio_output: device("meta.audioOutput.label", "Audio output", &self.audio_output, &["default"])?,
            game_language: choice("meta.gameLanguage.label", "Game language", &self.game_language, GAME_LANGUAGES)?,
            scripted_pad: self.scripted_pad,
            grip_right: range("meta.gripRight.label", "Grip offset to the right", self.grip_right, -0.5, 0.5)?,
            grip_up: range("meta.gripUp.label", "Grip offset up", self.grip_up, -0.5, 0.5)?,
            grip_forward: range("meta.gripForward.label", "Grip offset forward", self.grip_forward, -0.2, 0.8)?,
            grip_pitch: range("meta.gripPitch.label", "Grip tilt up", self.grip_pitch, -90.0, 90.0)?,
            grip_yaw: range("meta.gripYaw.label", "Grip turn right", self.grip_yaw, -90.0, 90.0)?,
            grip_roll: range("meta.gripRoll.label", "Grip roll", self.grip_roll, -90.0, 90.0)?,
            bind_cross: choice("meta.bindCross.label", "Cross", &self.bind_cross, CONTROLLER_INPUTS)?,
            bind_circle: choice("meta.bindCircle.label", "Circle", &self.bind_circle, CONTROLLER_INPUTS)?,
            bind_square: choice("meta.bindSquare.label", "Square", &self.bind_square, CONTROLLER_INPUTS)?,
            bind_triangle: choice("meta.bindTriangle.label", "Triangle", &self.bind_triangle, CONTROLLER_INPUTS)?,
            bind_l1: choice("meta.bindL1.label", "L1", &self.bind_l1, CONTROLLER_INPUTS)?,
            bind_r1: choice("meta.bindR1.label", "R1", &self.bind_r1, CONTROLLER_INPUTS)?,
            bind_l2: choice("meta.bindL2.label", "L2", &self.bind_l2, CONTROLLER_INPUTS)?,
            bind_r2: choice("meta.bindR2.label", "R2", &self.bind_r2, CONTROLLER_INPUTS)?,
            bind_l3: choice("meta.bindL3.label", "L3", &self.bind_l3, CONTROLLER_INPUTS)?,
            bind_r3: choice("meta.bindR3.label", "R3", &self.bind_r3, CONTROLLER_INPUTS)?,
            bind_options: choice("meta.bindOptions.label", "OPTIONS", &self.bind_options, CONTROLLER_INPUTS)?,
            dpad_shift: choice("meta.dpadShift.label", "Directional buttons", &self.dpad_shift, DPAD_SHIFTS)?,
            walk_direction: choice("meta.walkDirection.label", "Walk direction", &self.walk_direction, WALK_DIRECTIONS)?,
            frame_rate: choice("meta.frameRate.label", "Frame rate", &self.frame_rate, FRAME_RATES)?,
            async_shaders: self.async_shaders,
            pixel_density: choice("meta.pixelDensity.label", "Pixel density", &self.pixel_density, PIXEL_DENSITIES)?,
            sharpness: range("meta.sharpness.label", "Sharpness", self.sharpness, 0.0, 1.0)?,
            brightness: range("meta.brightness.label", "Brightness", self.brightness, 50.0, 120.0)?,
            fov_source: choice("meta.fovSource.label", "Field of view of", &self.fov_source, FOV_SOURCES)?,
            field_of_view: fov,
            shadow_quality: choice("meta.shadowQuality.label", "Shadow quality", &self.shadow_quality, SHADOW_QUALITIES)?,
            anisotropic_filtering: choice("meta.anisotropicFiltering.label", "Anisotropic filtering", &self.anisotropic_filtering, ANISOTROPIC_FILTERS)?,
            antialiasing: choice("meta.antialiasing.label", "Antialiasing", &self.antialiasing, ANTIALIASING_MODES)?,
            shadow_resolution: choice("meta.shadowResolution.label", "Shadow resolution", &self.shadow_resolution, SHADOW_RESOLUTIONS)?,
            shadow_distance: range("meta.shadowDistance.label", "Shadow distance", self.shadow_distance, 0.5, 2.0)?,
            view_distance: range("meta.viewDistance.label", "View distance", self.view_distance, 0.5, 3.0)?,
            ambient_occlusion: choice("meta.ambientOcclusion.label", "Ambient occlusion", &self.ambient_occlusion, AMBIENT_OCCLUSION_LEVELS)?,
            reflections: choice("meta.reflections.label", "Reflections", &self.reflections, REFLECTION_QUALITIES)?,
            detail_mode: choice("meta.detailMode.label", "Detail", &self.detail_mode, DETAIL_MODES)?,
            texture_pool: choice("meta.texturePool.label", "Texture memory", &self.texture_pool, TEXTURE_POOLS)?,
            effects: choice("meta.effects.label", "Effects", &self.effects, EFFECTS)?,
            fps_counter: self.fps_counter,
            frame_stats: self.frame_stats,
            mod_free_turn: self.mod_free_turn,
            mod_two_hand_aim: self.mod_two_hand_aim,
            mod_grip_double_lock: self.mod_grip_double_lock,
            mod_night_vision: self.mod_night_vision,
            mod_night_prepper: self.mod_night_prepper,
            mod_night_cargo: self.mod_night_cargo,
            mod_map_brightness: self.mod_map_brightness,
            mod_controller_icons: self.mod_controller_icons,
            mod_manual_reload: self.mod_manual_reload,
            gun_hand: choice("meta.gunHand.label", "Gun hand", &self.gun_hand, GUN_HANDS)?,
            dust: self.dust,
            clean_picture: self.clean_picture,
            check_updates: self.check_updates,
            appear_offline: self.appear_offline,
            use_private_server: self.use_private_server,
            private_server,
        })
    }

    /// Reads stored settings field by field; a missing or invalid value falls back to its default.
    pub fn from_stored(v: &Value) -> Settings {
        let defaults = Settings::default();
        let Some(stored) = v.as_object() else { return defaults };
        let mut stored = stored.clone();
        for (key, game) in GAME_VALUES {
            if stored.get(*key).and_then(Value::as_str) == Some("default") {
                stored.insert((*key).into(), Value::from(*game));
            }
        }
        let stored = &stored;
        let default_map = match serde_json::to_value(&defaults) {
            Ok(Value::Object(m)) => m,
            _ => return defaults,
        };
        let mut whole = default_map.clone();
        whole.extend(stored.iter().filter(|(k, _)| default_map.contains_key(*k)).map(|(k, v)| (k.clone(), v.clone())));
        if let Some(ok) = serde_json::from_value::<Settings>(Value::Object(whole)).ok().and_then(|s| s.normalized().ok()) {
            return ok;
        }
        let mut result = defaults.clone();
        let mut keys: Vec<&String> = default_map.keys().collect();
        keys.sort_by_key(|k| k.as_str() != "privateServer");
        for key in keys {
            let Some(value) = stored.get(key) else { continue };
            let mut candidate: Map<String, Value> = match serde_json::to_value(&result) {
                Ok(Value::Object(m)) => m,
                _ => continue,
            };
            candidate.insert(key.clone(), value.clone());
            let Ok(parsed) = serde_json::from_value::<Settings>(Value::Object(candidate)) else { continue };
            if let Ok(ok) = parsed.normalized() {
                result = ok;
            }
        }
        result
    }

    pub fn server(&self) -> String {
        if self.use_private_server && !self.private_server.is_empty() {
            self.private_server.clone()
        } else {
            default_server().to_string()
        }
    }

    /// What the player sees for the configured server: the default address is never shown.
    pub fn server_name(&self) -> Msg {
        server_name(&self.server())
    }

    /// The settings of a warm-up round: gamepad, no microphone.
    pub fn for_warmup(&self) -> Settings {
        Settings { scripted_pad: true, microphone: "off".into(), fps_counter: false, frame_stats: false, ..self.clone() }
    }

    /// The emulator environment of a warm-up round: no headset (`SHADPS4_OPENXR=0`, the game shows
    /// in its window), the input script that plays it and the PlayStation VR's field of view.
    pub fn warmup_environment(&self, script: &str) -> Vec<(&'static str, String)> {
        let mut env = self.for_warmup().environment();
        for (k, v) in env.iter_mut() {
            match *k {
                "SHADPS4_OPENXR" => *v = "0".into(),
                "SHADPS4_INPUT_SCRIPT" => *v = script.into(),
                "SHADPS4_VR_DESKTOP_VIEW" | "SHADPS4_VR_DESKTOP_CROP" | "SHADPS4_VR_FOV_OF" => v.clear(),
                _ => {}
            }
        }
        env
    }

    /// The environment of a launch that only prepares the shaders and exits before the game runs:
    /// the normal one without the headset, and so with the PlayStation VR's field of view.
    pub fn prepare_environment(&self) -> Vec<(&'static str, String)> {
        let mut env = self.environment();
        for (k, v) in env.iter_mut() {
            match *k {
                "SHADPS4_OPENXR" => *v = "0".into(),
                "SHADPS4_PREPARE_SHADERS" => *v = "1".into(),
                "SHADPS4_VR_FOV_OF" => v.clear(),
                _ => {}
            }
        }
        env
    }

    /// `pak_inputs()` with the warm-up lobby (1 player, 8 s countdown).
    pub fn warmup_pak_inputs(&self) -> Vec<String> {
        let mut v = vec![WARMUP_PLAYERS.to_string(), WARMUP_COUNTDOWN.to_string()];
        v.extend(self.pak_inputs());
        v
    }

    /// `SHADPS4_XR_BINDINGS`: "<button>=<input>" for each gamepad button, separated by commas.
    pub fn bindings(&self) -> String {
        [
            ("cross", &self.bind_cross),
            ("circle", &self.bind_circle),
            ("square", &self.bind_square),
            ("triangle", &self.bind_triangle),
            ("l1", &self.bind_l1),
            ("r1", &self.bind_r1),
            ("l2", &self.bind_l2),
            ("r2", &self.bind_r2),
            ("l3", &self.bind_l3),
            ("r3", &self.bind_r3),
            ("options", &self.bind_options),
        ]
        .iter()
        .map(|(button, input)| format!("{button}={input}"))
        .collect::<Vec<_>>()
        .join(",")
    }

    /// The gun is in the left hand: only with the full VR mode, on the headset's controllers.
    pub fn left_handed(&self) -> bool {
        !self.scripted_pad && self.mod_manual_reload && self.gun_hand == "left"
    }

    /// Emulator arguments after `-g <eboot>`: `--show-fps` for the FPS counter.
    pub fn extra_args(&self) -> Vec<&'static str> {
        if self.fps_counter { vec!["--show-fps"] } else { Vec::new() }
    }

    /// Environment of the emulator: a fixed part plus the settings.
    /// An empty value means the variable is removed.
    pub fn environment(&self) -> Vec<(&'static str, String)> {
        let aim = !self.scripted_pad;
        let mut env: Vec<(&'static str, String)> = vec![
            ("SHADPS4_VR", "1".into()),
            ("SHADPS4_OPENXR", "1".into()),
            ("SHADPS4_XR_WAIT", "0".into()),
            ("SHADPS4_XR_PAUSE", "0".into()),
            ("SHADPS4_XR_GAMEPAD_LAYOUT", "1".into()),
            ("SHADPS4_XR_PAD_HAND", if self.left_handed() { "left" } else { "right" }.into()),
            ("SHADPS4_VR_PACE", "1".into()),
            ("SHADPS4_NATIVE_CLIP_DISTANCE", "1".into()),
            ("SHADPS4_TITLE_RESOLUTION", "title".into()),
            ("SHADPS4_TITLE_EYE_WIDTH", String::new()),
            ("SHADPS4_INPUT_SCRIPT", String::new()),
            ("SHADPS4_LIVE_INPUT", String::new()),
            // The window on the monitor shows one eye filling it, as a TV next to a PS4 does;
            // the headset has a frame of its own and is not affected.
            ("SHADPS4_VR_DESKTOP_VIEW", "spectator".into()),
            ("SHADPS4_VR_DESKTOP_CROP", "1".into()),
        ];
        env.push((
            "SHADPS4_XR_PAD_OFFSET",
            if aim {
                format!("{},{},{}", fmt_g(self.grip_right), fmt_g(self.grip_up), fmt_g(-self.grip_forward))
            } else {
                "0,0,0".into()
            },
        ));
        env.push((
            "SHADPS4_XR_PAD_ROTATION",
            if aim {
                format!("{},{},{}", fmt_g(self.grip_pitch), fmt_g(self.grip_yaw), fmt_g(self.grip_roll))
            } else {
                "0,0,0".into()
            },
        ));
        env.push(("SHADPS4_VR_FULL_MODE", if aim && self.mod_manual_reload { "1" } else { "" }.into()));
        let two_hand = aim && self.mod_two_hand_aim && !self.mod_manual_reload;
        env.push(("SHADPS4_VR_TWO_HAND", if two_hand { "1" } else { "" }.into()));
        let grip_lock = aim && self.mod_grip_double_lock && self.mod_manual_reload;
        env.push(("SHADPS4_VR_GRIP_LOCK", if grip_lock { "1" } else { "" }.into()));
        let goggles = aim && self.mod_night_vision && self.mod_manual_reload;
        env.push(("SHADPS4_VR_NIGHT_VISION", if goggles { "1" } else { "" }.into()));
        let night: Vec<&str> = [(self.mod_night_prepper, "L_Prepper"), (self.mod_night_cargo, "L_Cargo")]
            .into_iter()
            .filter_map(|(on, map)| (aim && on).then_some(map))
            .collect();
        env.push(("SHADPS4_VR_NIGHT_MAPS", night.join(",")));
        env.push(("SHADPS4_VR_MAP_BRIGHTNESS", if aim && self.mod_map_brightness { "1" } else { "" }.into()));
        env.push(("SHADPS4_VR_DUST", if self.dust { "1" } else { "" }.into()));
        env.push(("SHADPS4_XR_BINDINGS", self.bindings()));
        env.push(("SHADPS4_XR_DPAD_SHIFT", self.dpad_shift.clone()));
        // 18 Dec: the game may not take r.MaxAnisotropy, so the emulator forces it as well.
        env.push((
            "SHADPS4_FORCE_ANISO",
            if self.anisotropic_filtering == GAME_ANISOTROPY { String::new() } else { self.anisotropic_filtering.clone() },
        ));
        env.push(("SHADPS4_VR_MOVE_DIRECTION", if self.walk_direction == "head" { "head" } else { "" }.into()));
        env.push(("SHADPS4_ASYNC_PIPELINES", if self.async_shaders { "1" } else { "0" }.into()));
        env.push((
            "SHADPS4_CONSOLE_LANGUAGE",
            if self.game_language == "default" { String::new() } else { self.game_language.clone() },
        ));
        env.push(("SHADPS4_FRAME_STATS", if self.frame_stats { "1" } else { "" }.into()));
        let at = Server::of(&self.server());
        let udp = if at.web || at.matching == crate::instance::SHADNET_PORT + 1 { String::new() } else { at.matching.to_string() };
        env.push(("SHADPS4_SHADNET_UDP_PORT", udp));
        env.push(("SHADPS4_P2P_RELAY", at.relay_override().unwrap_or_default()));
        env.push(("SHADPS4_VR_SHARPEN", fmt_g(self.sharpness)));
        env.push(("SHADPS4_VR_BRIGHTNESS", fmt_g(self.brightness)));
        env.push(("SHADPS4_VR_FOV_OF", if self.fov_source == "headset" { "headset" } else { "" }.into()));
        env.push((
            "SHADPS4_VR_FOV",
            if self.field_of_view == 100.0 { String::new() } else { format!("{}", self.field_of_view as i64) },
        ));
        env.push((
            "SHADPS4_VR_REFRESH_RATE",
            if self.frame_rate == "60" { String::new() } else { self.frame_rate.clone() },
        ));
        // Set only for `prepare_environment`: inherited, it would end the game before it starts.
        env.push(("SHADPS4_PREPARE_SHADERS", String::new()));
        // Inherited, these would leave the store unmade or not whole in prepare mode.
        for name in ["SHADPS4_PREBUILD_SHADERS", "SHADPS4_PREBUILD_LIMIT", "SHADPS4_SCORE_PREBUILT"] {
            env.push((name, String::new()));
        }
        env
    }

    /// Engine settings that go through the game's ini files.
    pub fn engine_entries(&self) -> Vec<String> {
        let mut v = Vec::new();
        if self.pixel_density != GAME_PIXEL_DENSITY {
            v.push(format!("vr.PixelDensity={}", self.pixel_density));
        }
        if self.shadow_quality != GAME_SHADOW_QUALITY {
            v.push(format!("r.ShadowQuality={}", self.shadow_quality));
        }
        if self.frame_rate != "60" {
            v.push(format!(
                "[/Script/MorpheusEditor.MorpheusRuntimeSettings]PSVRFrameSequence={}",
                if self.frame_rate == "90" { "Render90Scanout90" } else { "Render120Scanout120" }
            ));
            v.push(
                "[/Script/Engine.Engine]SmoothedFrameRateRange=(LowerBound=(Type=Inclusive,Value=22.000000),\
                 UpperBound=(Type=Exclusive,Value=240.000000))"
                    .into(),
            );
            v.push("r.NumBufferedOcclusionQueries=2".into());
        }
        if self.anisotropic_filtering != GAME_ANISOTROPY {
            v.push(format!("r.MaxAnisotropy={}", self.anisotropic_filtering));
        }
        if let Some(i) = ["none", "fxaa", "taa", "msaa"].iter().position(|m| *m == self.antialiasing) {
            v.push(format!("r.DefaultFeature.AntiAliasing={i}"));
            // The game's own quality level leaves post-process antialiasing off (as on a base
            // PS4), which silences FXAA and TAA: this turns it on for them. MSAA needs none.
            if let Some(quality) = [Some(0), Some(4), Some(3), None][i] {
                v.push(format!("r.PostProcessAAQuality={quality}"));
            } else {
                // With MSAA the game's capsule shadows leave every lit surface of a map black
                // in the emulator (only emissive ones stay): they are turned off with it.
                v.push("r.CapsuleShadows=0".into());
            }
        }
        if self.shadow_resolution != GAME_SHADOW_RESOLUTION {
            v.push(format!("r.Shadow.MaxResolution={}", self.shadow_resolution));
            v.push(format!("r.Shadow.MaxCSMResolution={}", self.shadow_resolution));
        }
        if self.shadow_distance != 1.0 {
            v.push(format!("r.Shadow.DistanceScale={}", fmt_g(self.shadow_distance)));
        }
        if self.view_distance != 1.0 {
            v.push(format!("r.ViewDistanceScale={}", fmt_g(self.view_distance)));
        }
        if self.ambient_occlusion != GAME_AMBIENT_OCCLUSION {
            v.push(format!("r.AmbientOcclusionLevels={}", self.ambient_occlusion));
        }
        if self.reflections != GAME_REFLECTIONS {
            v.push(format!("r.SSR.Quality={}", self.reflections));
        }
        if self.detail_mode != GAME_DETAIL_MODE {
            v.push(format!("r.DetailMode={}", self.detail_mode));
        }
        if self.texture_pool != GAME_TEXTURE_POOL {
            v.push(format!("r.Streaming.PoolSize={}", self.texture_pool));
        }
        match self.effects.as_str() {
            "high" => {
                // 18 Dec: 1.5 made the cargo ship darker than Default (thicker haze): 1.2.
                v.push("r.EmitterSpawnRateScale=1.2".into());
                v.push("r.ParticleLODBias=-1".into());
            }
            "max" => {
                v.push("r.EmitterSpawnRateScale=2".into());
                v.push("r.ParticleLODBias=-2".into());
            }
            _ => {}
        }
        if self.clean_picture {
            // The tonemapper's grain (noise against banding) is sharpened into a fuzz over
            // plain surfaces, the sky most (19 Dec, G: "a little fuzz over it"): no grain then.
            v.push("r.Tonemapper.GrainQuantization=0".into());
            // The maps' own film grain, sharpened the same way (19 Dec, G: textures look "like a
            // lace curtain"; a picture of the Warehouse showed fine noise over every surface,
            // still there with the grain quantization off). Tonemapper quality 3 keeps contrast,
            // vignette and tint, and drops the grain.
            v.push("r.Tonemapper.Quality=3".into());
            // The other camera effects that soften a headset's picture (19 Dec, G after the
            // grain went: "any other bits we can do?"): colour fringing, depth of field and
            // motion blur off.
            v.push("r.SceneColorFringeQuality=0".into());
            v.push("r.DepthOfFieldQuality=0".into());
            v.push("r.MotionBlurQuality=0".into());
            // 19 Dec (G: players far off look darker and rougher until they come close): the
            // characters keep their full model at every distance (a negative bias clamps to the
            // first, most detailed one).
            v.push("r.SkeletalMeshLODBias=-10".into());
        }
        v
    }

    /// What the controller icons show: the bindings and the input held for the directional buttons,
    /// or the full VR mode's fixed controls, with the bound cross and circle in the menus.
    pub fn icons_spec(&self) -> String {
        if self.mod_manual_reload {
            let icons = if self.gun_hand == "left" { FULL_VR_ICONS_LEFT } else { FULL_VR_ICONS };
            let (bindings, shift) = icons.split_once(';').unwrap_or((icons, ""));
            format!("{bindings},menucross={},menucircle={};{shift}", self.bind_cross, self.bind_circle)
        } else {
            format!("{};{}", self.bindings(), self.dpad_shift)
        }
    }

    /// The pak inputs; the pak is rebuilt when this changes. The lobby keeps the game's own rules.
    pub fn pak_inputs(&self) -> Vec<String> {
        let mut v = self.engine_entries();
        if self.mod_controller_icons {
            v.push(format!("{}{}", crate::modpak::ICONS, self.icons_spec()));
        }
        v.push(format!("{}5", crate::modpak::FIXES));
        let address = self.server();
        let server = Server::services(&address);
        if server != LOCAL_SERVER {
            v.push(format!("--server={server}"));
        }
        v
    }

    pub fn mic_device(&self) -> String {
        match self.microphone.as_str() {
            "off" => "None".into(),
            "default" => "Default Device".into(),
            other => other.into(),
        }
    }

    pub fn output_device(&self) -> String {
        if self.audio_output == "default" { "Default Device".into() } else { self.audio_output.clone() }
    }
}

/// Python's "%g": six significant digits, trailing zeros removed, exponent outside 1e-4..1e6.
pub fn fmt_g(v: f64) -> String {
    if v == 0.0 {
        return if v.is_sign_negative() { "-0".into() } else { "0".into() };
    }
    if !v.is_finite() {
        return if v.is_nan() { "nan".into() } else if v > 0.0 { "inf".into() } else { "-inf".into() };
    }
    let sci = format!("{v:.5e}");
    let (mantissa, exp) = sci.split_once('e').unwrap_or((&sci, "0"));
    let exp: i32 = exp.parse().unwrap_or(0);
    let strip = |s: &str| -> String {
        if s.contains('.') { s.trim_end_matches('0').trim_end_matches('.').to_string() } else { s.to_string() }
    };
    if exp < -4 || exp >= 6 {
        let sign = if exp < 0 { '-' } else { '+' };
        format!("{}e{}{:02}", strip(mantissa), sign, exp.abs())
    } else {
        let decimals = (5 - exp).max(0) as usize;
        strip(&format!("{v:.decimals$}"))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn g_format_matches_python() {
        assert_eq!(fmt_g(0.0), "0");
        assert_eq!(fmt_g(-0.0), "-0");
        assert_eq!(fmt_g(0.07), "0.07");
        assert_eq!(fmt_g(-0.3), "-0.3");
        assert_eq!(fmt_g(0.30000000000000004), "0.3");
        assert_eq!(fmt_g(0.5), "0.5");
        assert_eq!(fmt_g(1.0), "1");
        assert_eq!(fmt_g(0.05), "0.05");
        assert_eq!(fmt_g(0.123456789), "0.123457");
        assert_eq!(fmt_g(0.00001), "1e-05");
        assert_eq!(fmt_g(1234567.0), "1.23457e+06");
        assert_eq!(fmt_g(-0.8), "-0.8");
    }

    fn env_map(s: &Settings) -> std::collections::HashMap<&'static str, String> {
        s.environment().into_iter().collect()
    }

    #[test]
    fn default_environment() {
        let e = env_map(&Settings::default());
        assert_eq!(e["SHADPS4_XR_PAD_OFFSET"], "0,0.07,-0.3");
        assert_eq!(e["SHADPS4_XR_PAD_ROTATION"], "0,0,0");
        assert_eq!(e["SHADPS4_ASYNC_PIPELINES"], "1");
        assert_eq!(e["SHADPS4_CONSOLE_LANGUAGE"], "");
        assert_eq!(e["SHADPS4_VR_SHARPEN"], "0");
        assert_eq!(e["SHADPS4_VR_BRIGHTNESS"], "100");
        assert_eq!(e["SHADPS4_VR_FOV"], "");
        assert_eq!(e["SHADPS4_VR_REFRESH_RATE"], "90");
        assert_eq!(e["SHADPS4_OPENXR"], "1");
        assert_eq!(e["SHADPS4_FRAME_STATS"], "");
        assert_eq!(e["SHADPS4_VR_FOV_OF"], "headset");
        assert_eq!(e["SHADPS4_VR_MOVE_DIRECTION"], "");
        assert!(Settings::default().extra_args().is_empty());
    }

    #[test]
    fn field_of_view_source_and_walk_direction() {
        let psvr = Settings { fov_source: "psvr".into(), walk_direction: "head".into(), ..Settings::default() };
        let e = env_map(&psvr.normalized().unwrap());
        assert_eq!((e["SHADPS4_VR_FOV_OF"].as_str(), e["SHADPS4_VR_MOVE_DIRECTION"].as_str()), ("", "head"));
        assert!(Settings { fov_source: "quest".into(), ..Settings::default() }.normalized().is_err());
        assert!(Settings { walk_direction: "hand".into(), ..Settings::default() }.normalized().is_err());
        // A settings file from before these settings gets the defaults.
        let older = Settings::from_stored(&json!({"fieldOfView": 80}));
        assert_eq!((older.fov_source.as_str(), older.walk_direction.as_str(), older.field_of_view), ("headset", "weapon", 80.0));
        let stored = Settings::from_stored(&json!({"fovSource": "psvr", "walkDirection": "sideways"}));
        assert_eq!((stored.fov_source.as_str(), stored.walk_direction.as_str()), ("psvr", "weapon"));
        // No headset in a warm-up round or a shader preparation: the PlayStation VR's view, as before.
        let warm: std::collections::HashMap<_, _> = Settings::default().warmup_environment("w.txt").into_iter().collect();
        let prep: std::collections::HashMap<_, _> = Settings::default().prepare_environment().into_iter().collect();
        assert_eq!((warm["SHADPS4_VR_FOV_OF"].as_str(), prep["SHADPS4_VR_FOV_OF"].as_str()), ("", ""));
    }

    #[test]
    fn diagnostics_match_fzh() {
        let s = Settings { fps_counter: true, frame_stats: true, ..Settings::default() };
        assert_eq!(s.extra_args(), vec!["--show-fps"]);
        assert_eq!(env_map(&s)["SHADPS4_FRAME_STATS"], "1");
        let stored = Settings::from_stored(&json!({"fpsCounter": true}));
        assert!(stored.fps_counter && !stored.frame_stats);
        let parsed: Settings = serde_json::from_value(json!({"frameRate": "60"})).unwrap();
        assert!(!parsed.fps_counter && !parsed.frame_stats);
        let w = s.for_warmup();
        assert!(w.extra_args().is_empty());
        let e: std::collections::HashMap<_, _> = s.warmup_environment("C:\\w.txt").into_iter().collect();
        assert_eq!(e["SHADPS4_FRAME_STATS"], "");
        assert_eq!((e["SHADPS4_SHADNET_UDP_PORT"].as_str(), e["SHADPS4_P2P_RELAY"].as_str()), ("", ""));
        let hosted = Settings { use_private_server: true, private_server: "box.example:40001:40002:40003:40004:40005".into(), ..Settings::default() };
        let h = env_map(&hosted.normalized().unwrap());
        assert_eq!((h["SHADPS4_SHADNET_UDP_PORT"].as_str(), h["SHADPS4_P2P_RELAY"].as_str()), ("40002", "box.example:40005"));
        let apart = Settings { private_server: "play.example/relay.example:9000".into(), ..hosted.clone() };
        let a = env_map(&apart.normalized().unwrap());
        assert_eq!((a["SHADPS4_SHADNET_UDP_PORT"].as_str(), a["SHADPS4_P2P_RELAY"].as_str()), ("", "relay.example:9000"));
        let several = Settings { private_server: "play.example/eu.example,us.example:9000".into(), ..hosted.clone() };
        let r = env_map(&several.normalized().unwrap());
        assert_eq!(r["SHADPS4_P2P_RELAY"], "eu.example:31316,us.example:9000");
        assert_eq!(several.pak_inputs().last().unwrap(), "--server=play.example");
        for bad in ["play.example/eu.example,", "play.example/eu.example, us.example", "play.example/eu.example,eu.example"] {
            assert!(Settings { private_server: bad.into(), ..hosted.clone() }.normalized().is_err(), "{bad}");
        }
        assert_eq!(apart.pak_inputs().last().unwrap(), "--server=play.example");
        assert_eq!(e["SHADPS4_OPENXR"], "0");
        assert_eq!(e["SHADPS4_VR_DESKTOP_VIEW"], "");
        assert_eq!(env_map(&s)["SHADPS4_VR_DESKTOP_VIEW"], "spectator");
        assert_eq!(e["SHADPS4_INPUT_SCRIPT"], "C:\\w.txt");
        assert_eq!(e["SHADPS4_XR_PAD_OFFSET"], "0,0,0");
        assert_eq!((e["SHADPS4_PREPARE_SHADERS"].as_str(), env_map(&s)["SHADPS4_PREPARE_SHADERS"].as_str()), ("", ""));
        let p: std::collections::HashMap<_, _> = s.prepare_environment().into_iter().collect();
        assert_eq!((p["SHADPS4_PREPARE_SHADERS"].as_str(), p["SHADPS4_OPENXR"].as_str(), p["SHADPS4_VR"].as_str()), ("1", "0", "1"));
        assert_eq!(p.len(), env_map(&s).len());
        assert_eq!((p["SHADPS4_PREBUILD_SHADERS"].as_str(), p["SHADPS4_PREBUILD_LIMIT"].as_str(), p["SHADPS4_SCORE_PREBUILT"].as_str()), ("", "", ""));
        assert_eq!(&s.warmup_pak_inputs()[..2], &["1".to_string(), "8".to_string()]);
        assert_eq!(&s.warmup_pak_inputs()[2..], &s.pak_inputs()[..]);
        assert_eq!(w.mic_device(), "None");
    }

    /// Reference values recorded from the earlier script launcher for the same settings (aim, it-IT,
    /// sharpness 0.5, 90 Hz, FPS counter and frame diagnostics on).
    #[test]
    fn matches_the_reference_environment() {
        let s = Settings {
            game_language: "it-IT".into(),
            sharpness: 0.5,
            fps_counter: true,
            frame_stats: true,
            ..Settings::default()
        };
        let e = env_map(&s);
        for (k, v) in [
            ("SHADPS4_XR_PAD_OFFSET", "0,0.07,-0.3"),
            ("SHADPS4_ASYNC_PIPELINES", "1"),
            ("SHADPS4_CONSOLE_LANGUAGE", "it-IT"),
            ("SHADPS4_FRAME_STATS", "1"),
            ("SHADPS4_VR_SHARPEN", "0.5"),
            ("SHADPS4_VR_FOV", ""),
            ("SHADPS4_VR_REFRESH_RATE", "90"),
        ] {
            assert_eq!(e[k], v, "{k}");
        }
        assert_eq!(s.extra_args(), vec!["--show-fps"]);
    }

    #[test]
    fn server_names_hide_the_default_address() {
        let official = server_name(default_server());
        assert_eq!((official.key, official.message.as_str()), ("server.official", "community server"));
        assert!(official.params.is_empty());
        let private = server_name("10.1.2.3");
        assert_eq!((private.key, private.params["address"].as_str()), ("server.private", Some("10.1.2.3")));
    }

    #[test]
    fn former_servers_are_a_list_of_addresses_without_relays() {
        assert!(former_list("").is_empty());
        assert_eq!(former_list("old.example"), vec!["old.example"]);
        assert_eq!(
            former_list("old.example:40001:40002:40003:40004:40005, 203.0.113.7,,a b,old.example:1,older.example/relay.example"),
            vec!["old.example:40001:40002:40003:40004:40005", "203.0.113.7"]
        );
    }

    #[test]
    fn pad_and_custom_environment() {
        let s = Settings {
            scripted_pad: true,
            game_language: "it-IT".into(),
            sharpness: 0.5,
            brightness: 75.0,
            field_of_view: 80.0,
            frame_rate: "60".into(),
            async_shaders: false,
            ..Settings::default()
        };
        let e = env_map(&s);
        assert_eq!(e["SHADPS4_XR_PAD_OFFSET"], "0,0,0");
        assert_eq!(e["SHADPS4_CONSOLE_LANGUAGE"], "it-IT");
        assert_eq!(e["SHADPS4_VR_SHARPEN"], "0.5");
        assert_eq!(e["SHADPS4_VR_BRIGHTNESS"], "75");
        assert_eq!(e["SHADPS4_VR_FOV"], "80");
        assert_eq!(e["SHADPS4_VR_REFRESH_RATE"], "");
        assert_eq!(e["SHADPS4_ASYNC_PIPELINES"], "0");
        let e = env_map(&Settings { grip_forward: 0.0, ..Settings::default() });
        assert_eq!(e["SHADPS4_XR_PAD_OFFSET"], "0,0.07,-0");
        let tilted = Settings { grip_pitch: 12.5, grip_yaw: -3.0, grip_roll: 1.0, ..Settings::default() };
        assert_eq!(env_map(&tilted)["SHADPS4_XR_PAD_ROTATION"], "12.5,-3,1");
        assert_eq!(env_map(&Settings { scripted_pad: true, ..tilted })["SHADPS4_XR_PAD_ROTATION"], "0,0,0");
    }

    #[test]
    fn bindings_of_the_controllers() {
        let e = env_map(&Settings::default());
        assert_eq!(
            e["SHADPS4_XR_BINDINGS"],
            "cross=a,circle=x,square=b,triangle=y,l1=lgrip,r1=rgrip,l2=ltrigger,r2=rtrigger,l3=lstick,r3=rstick,options=menu"
        );
        assert_eq!(e["SHADPS4_XR_DPAD_SHIFT"], "rgrip");
        let swapped = Settings { bind_cross: "b".into(), bind_square: "a".into(), bind_r1: "none".into(), dpad_shift: "menu".into(), ..Settings::default() };
        let e = env_map(&swapped.normalized().unwrap());
        assert!(e["SHADPS4_XR_BINDINGS"].starts_with("cross=b,circle=x,square=a,"));
        assert!(e["SHADPS4_XR_BINDINGS"].contains(",r1=none,"));
        assert_eq!(e["SHADPS4_XR_DPAD_SHIFT"], "menu");
        assert!(Settings { bind_l1: "pedal".into(), ..Settings::default() }.normalized().is_err());
        assert!(Settings { dpad_shift: "a".into(), ..Settings::default() }.normalized().is_err());
        // A choice of controller stored by an older launcher is left out; a bad binding falls back alone.
        let stored = Settings::from_stored(&json!({"controller": "pad", "bindCross": "b", "bindL1": "pedal"}));
        assert_eq!((stored.bind_cross.as_str(), stored.bind_l1.as_str(), stored.scripted_pad), ("b", "lgrip", false));
        assert_eq!(serde_json::to_value(Settings::default()).unwrap().get("scriptedPad"), None);
    }

    #[test]
    fn controller_icons_follow_the_bindings_into_the_pak() {
        let icons = |s: &Settings| s.pak_inputs().into_iter().find(|a| a.starts_with("--icons="));
        assert_eq!(icons(&Settings::default()), None);
        let on = Settings { mod_controller_icons: true, ..Settings::default() };
        assert_eq!(
            icons(&on).unwrap(),
            "--icons=cross=a,circle=x,square=b,triangle=y,l1=lgrip,r1=rgrip,l2=ltrigger,r2=rtrigger,l3=lstick,r3=rstick,options=menu;rgrip"
        );
        // Another binding or another shift is another pak.
        let rebound = Settings { bind_cross: "b".into(), ..on.clone() };
        let shifted = Settings { dpad_shift: "menu".into(), ..on.clone() };
        assert_ne!(icons(&rebound), icons(&on));
        assert!(icons(&shifted).unwrap().ends_with(";menu"));
        // With the mod off the bindings leave the pak alone.
        assert_eq!(Settings { bind_cross: "b".into(), ..Settings::default() }.pak_inputs(), Settings::default().pak_inputs());
        assert!(Settings::from_stored(&json!({"modControllerIcons": true})).mod_controller_icons);
    }

    #[test]
    fn grip_lock_only_with_the_full_vr_mode() {
        assert_eq!(env_map(&Settings::default())["SHADPS4_VR_GRIP_LOCK"], "");
        let lock = Settings { mod_grip_double_lock: true, ..Settings::default() };
        assert_eq!(env_map(&lock)["SHADPS4_VR_GRIP_LOCK"], "");
        let mode = Settings { mod_manual_reload: true, ..lock };
        assert_eq!(env_map(&mode)["SHADPS4_VR_GRIP_LOCK"], "1");
        assert_eq!(env_map(&Settings { scripted_pad: true, ..mode })["SHADPS4_VR_GRIP_LOCK"], "");
    }

    #[test]
    fn night_mods() {
        let off = env_map(&Settings::default());
        for name in ["SHADPS4_VR_NIGHT_VISION", "SHADPS4_VR_NIGHT_MAPS", "SHADPS4_VR_MAP_BRIGHTNESS"] {
            assert_eq!(off[name], "", "{name}");
        }
        // The goggles are put on by hand: only in the full VR mode.
        let goggles = Settings { mod_night_vision: true, ..Settings::default() };
        assert_eq!(env_map(&goggles)["SHADPS4_VR_NIGHT_VISION"], "");
        let all = Settings { mod_manual_reload: true, mod_night_prepper: true, mod_night_cargo: true, mod_map_brightness: true, ..goggles };
        let env = env_map(&all);
        assert_eq!(env["SHADPS4_VR_NIGHT_VISION"], "1");
        assert_eq!(env["SHADPS4_VR_NIGHT_MAPS"], "L_Prepper,L_Cargo");
        assert_eq!(env["SHADPS4_VR_MAP_BRIGHTNESS"], "1");
        assert_eq!(env_map(&Settings { mod_night_prepper: false, ..all.clone() })["SHADPS4_VR_NIGHT_MAPS"], "L_Cargo");
        let warm: std::collections::HashMap<_, _> = all.warmup_environment("w.txt").into_iter().collect();
        for name in ["SHADPS4_VR_NIGHT_VISION", "SHADPS4_VR_NIGHT_MAPS", "SHADPS4_VR_MAP_BRIGHTNESS"] {
            assert_eq!(warm[name], "", "{name}");
        }
        assert_eq!(all.normalized().unwrap(), all);
    }

    #[test]
    fn two_hand_aim_only_with_the_controllers_and_without_the_full_vr_mode() {
        assert_eq!(env_map(&Settings::default())["SHADPS4_VR_TWO_HAND"], "");
        // Stored by a launcher from before 0.8.0 too.
        let on = Settings::from_stored(&json!({"modTwoHandAim": true}));
        assert_eq!(on, Settings { mod_two_hand_aim: true, ..Settings::default() });
        assert_eq!(env_map(&on)["SHADPS4_VR_TWO_HAND"], "1");
        assert_eq!(env_map(&on)["SHADPS4_VR_FULL_MODE"], "");
        assert_eq!(env_map(&Settings { scripted_pad: true, ..on.clone() })["SHADPS4_VR_TWO_HAND"], "");
        let mode = Settings { mod_manual_reload: true, ..on.clone() };
        assert_eq!(env_map(&mode)["SHADPS4_VR_TWO_HAND"], "");
        assert_eq!(env_map(&mode)["SHADPS4_VR_FULL_MODE"], "1");
        let warm: std::collections::HashMap<_, _> = on.warmup_environment("w.txt").into_iter().collect();
        assert_eq!(warm["SHADPS4_VR_TWO_HAND"], "");
        assert!(!Settings::from_stored(&json!({"modTwoHandAim": "yes"})).mod_two_hand_aim);
    }

    #[test]
    fn engine_entries_match_fzh() {
        let s = Settings {
            pixel_density: "2.0".into(),
            shadow_quality: "0".into(),
            frame_rate: "90".into(),
            anisotropic_filtering: "16".into(),
            antialiasing: "taa".into(),
            clean_picture: false,
            use_private_server: true,
            private_server: LOCAL_SERVER.into(),
            ..Settings::default()
        };
        assert_eq!(
            s.pak_inputs(),
            vec![
                "vr.PixelDensity=2.0",
                "r.ShadowQuality=0",
                "[/Script/MorpheusEditor.MorpheusRuntimeSettings]PSVRFrameSequence=Render90Scanout90",
                "[/Script/Engine.Engine]SmoothedFrameRateRange=(LowerBound=(Type=Inclusive,Value=22.000000),UpperBound=(Type=Exclusive,Value=240.000000))",
                "r.NumBufferedOcclusionQueries=2",
                "r.MaxAnisotropy=16",
                "r.DefaultFeature.AntiAliasing=2",
                "r.PostProcessAAQuality=3",
                "--fixes=5",
            ]
        );
        let s = Settings { frame_rate: "120".into(), clean_picture: false, ..Settings::default() };
        let e = s.engine_entries();
        assert!(e[0].ends_with("Render120Scanout120"));
        assert_eq!(&e[e.len() - 2..], &["r.DefaultFeature.AntiAliasing=0", "r.PostProcessAAQuality=0"]);
        let msaa = Settings { antialiasing: "msaa".into(), frame_rate: "60".into(), clean_picture: false, ..Settings::default() };
        assert_eq!(msaa.engine_entries(), vec!["r.DefaultFeature.AntiAliasing=3", "r.CapsuleShadows=0"]);
        assert!(Settings { antialiasing: "fxaa".into(), ..Settings::default() }.normalized().is_err());
        assert!(Settings { shadow_quality: "6".into(), ..Settings::default() }.normalized().is_err());
        assert!(Settings { view_distance: 4.0, ..Settings::default() }.normalized().is_err());
        let rich = Settings {
            frame_rate: "60".into(),
            antialiasing: "msaa".into(),
            shadow_resolution: "4096".into(),
            shadow_distance: 1.5,
            view_distance: 2.0,
            ambient_occlusion: "3".into(),
            reflections: "2".into(),
            detail_mode: "1".into(),
            texture_pool: "2000".into(),
            effects: "high".into(),
            clean_picture: false,
            ..Settings::default()
        };
        assert_eq!(
            rich.normalized().unwrap().engine_entries(),
            vec![
                "r.DefaultFeature.AntiAliasing=3",
                "r.CapsuleShadows=0",
                "r.Shadow.MaxResolution=4096",
                "r.Shadow.MaxCSMResolution=4096",
                "r.Shadow.DistanceScale=1.5",
                "r.ViewDistanceScale=2",
                "r.AmbientOcclusionLevels=3",
                "r.SSR.Quality=2",
                "r.DetailMode=1",
                "r.Streaming.PoolSize=2000",
                "r.EmitterSpawnRateScale=1.2",
                "r.ParticleLODBias=-1",
            ]
        );
        assert!(Settings { effects: "ultra".into(), ..Settings::default() }.normalized().is_err());
        assert_eq!(
            Settings { effects: "max".into(), antialiasing: "msaa".into(), frame_rate: "60".into(), clean_picture: false, ..Settings::default() }
                .engine_entries(),
            vec!["r.DefaultFeature.AntiAliasing=3", "r.CapsuleShadows=0", "r.EmitterSpawnRateScale=2", "r.ParticleLODBias=-2"]
        );
        let mode = Settings { mod_manual_reload: true, ..Settings::default() };
        assert!(mode.environment().contains(&("SHADPS4_VR_FULL_MODE", "1".to_string())));
        assert!(Settings::default().environment().contains(&("SHADPS4_VR_FULL_MODE", String::new())));
    }

    /// The pak entries of the settings at the game's own values, as "default" wrote them.
    const AT_GAME_VALUES: [&str; 2] = ["r.DefaultFeature.AntiAliasing=0", "r.PostProcessAAQuality=0"];

    #[test]
    fn game_values_write_nothing() {
        let own = Settings { frame_rate: "60".into(), clean_picture: false, ..Settings::default() };
        assert_eq!(own.engine_entries(), AT_GAME_VALUES);
        assert_eq!(env_map(&own)["SHADPS4_FORCE_ANISO"], "");
        // One step off the game's value is written, each on its own.
        for (off, entry) in [
            (Settings { pixel_density: "1.2".into(), ..own.clone() }, "vr.PixelDensity=1.2"),
            (Settings { shadow_quality: "4".into(), ..own.clone() }, "r.ShadowQuality=4"),
            (Settings { shadow_resolution: "1024".into(), ..own.clone() }, "r.Shadow.MaxResolution=1024"),
            (Settings { ambient_occlusion: "1".into(), ..own.clone() }, "r.AmbientOcclusionLevels=1"),
            (Settings { reflections: "1".into(), ..own.clone() }, "r.SSR.Quality=1"),
            (Settings { detail_mode: "1".into(), ..own.clone() }, "r.DetailMode=1"),
            (Settings { texture_pool: "1500".into(), ..own.clone() }, "r.Streaming.PoolSize=1500"),
            (Settings { anisotropic_filtering: "8".into(), ..own.clone() }, "r.MaxAnisotropy=8"),
        ] {
            assert!(off.normalized().unwrap().engine_entries().contains(&entry.to_string()), "{entry}");
        }
        assert_eq!(env_map(&Settings { anisotropic_filtering: "16".into(), ..own })["SHADPS4_FORCE_ANISO"], "16");
    }

    #[test]
    fn stored_default_loads_as_the_game_value() {
        let older = Settings::from_stored(&json!({
            "pixelDensity": "default",
            "shadowQuality": "default",
            "shadowResolution": "default",
            "ambientOcclusion": "default",
            "reflections": "default",
            "detailMode": "default",
            "texturePool": "default",
            "anisotropicFiltering": "default",
            "antialiasing": "default",
            "effects": "default",
            "frameRate": "60",
            "cleanPicture": false
        }));
        assert_eq!(older, Settings { frame_rate: "60".into(), clean_picture: false, ..Settings::default() });
        assert_eq!(
            (older.pixel_density.as_str(), older.shadow_quality.as_str(), older.texture_pool.as_str(), older.antialiasing.as_str()),
            ("1.0", "3", "1200", "none")
        );
        assert_eq!(older.engine_entries(), AT_GAME_VALUES);
        // A value chosen beside them stays, and "default" is no longer accepted from the UI.
        let mixed = Settings::from_stored(&json!({"pixelDensity": "default", "shadowQuality": "0", "anisotropicFiltering": "16"}));
        assert_eq!((mixed.pixel_density.as_str(), mixed.shadow_quality.as_str(), mixed.anisotropic_filtering.as_str()), ("1.0", "0", "16"));
        assert!(Settings { pixel_density: "default".into(), ..Settings::default() }.normalized().is_err());
        assert!(Settings { antialiasing: "default".into(), ..Settings::default() }.normalized().is_err());
    }

    #[test]
    fn clean_picture_follows_its_switch() {
        const CLEAN: [&str; 6] = [
            "r.Tonemapper.GrainQuantization=0",
            "r.Tonemapper.Quality=3",
            "r.SceneColorFringeQuality=0",
            "r.DepthOfFieldQuality=0",
            "r.MotionBlurQuality=0",
            "r.SkeletalMeshLODBias=-10",
        ];
        let on = Settings { frame_rate: "60".into(), ..Settings::default() };
        assert!(on.clean_picture && on.sharpness == 0.0);
        assert_eq!(&on.engine_entries()[2..], CLEAN);
        let off = Settings { clean_picture: false, sharpness: 0.5, ..on };
        assert_eq!(off.engine_entries(), AT_GAME_VALUES);
        assert!(Settings::from_stored(&json!({"sharpness": 0.5})).clean_picture);
    }

    #[test]
    fn mod_switches_reach_the_emulator_one_each() {
        let names = ["SHADPS4_VR_FULL_MODE", "SHADPS4_VR_DUST"];
        let flags = |s: &Settings| {
            let e = env_map(s);
            names.map(|n| e[n].clone())
        };
        assert_eq!(flags(&Settings::default()), ["", ""]);
        let gone = ["SHADPS4_VR_FAKE_MOVE", "SHADPS4_VR_HEAD_LIFT", "SHADPS4_VR_FREE_ARM", "SHADPS4_VR_HAND_GRENADES", "SHADPS4_VR_MANUAL_RELOAD", "SHADPS4_VR_GRIP_DOUBLE_LOCK"];
        let mode = Settings { mod_manual_reload: true, ..Settings::default() };
        assert!(gone.iter().all(|n| !env_map(&mode).contains_key(n)));
        assert_eq!(flags(&mode), ["1", ""]);
        assert_eq!(flags(&Settings { dust: true, ..Settings::default() }), ["", "1"]);
        // No headset controllers in a warm-up round: no full VR mode in it.
        let all = Settings { mod_manual_reload: true, dust: true, ..Settings::default() };
        let warm: std::collections::HashMap<_, _> = all.warmup_environment("w.txt").into_iter().collect();
        assert_eq!(names.map(|n| warm[n].as_str()), ["", "1"]);
    }

    #[test]
    fn stored_hand_switches_are_ignored() {
        // The free arm, hand grenades and head lift are part of the one mode now: a
        // settings.json that still has them loads, whole, with them left out.
        let stored = Settings::from_stored(&json!({"modFreeArm": true, "modHandGrenades": true, "modHeadLift": true, "dust": true}));
        assert_eq!(stored, Settings { dust: true, ..Settings::default() });
        assert!(!stored.mod_manual_reload);
        let mode = Settings::from_stored(&json!({"modManualReload": true, "modFreeArm": false}));
        assert_eq!(mode, Settings { mod_manual_reload: true, ..Settings::default() });
    }

    #[test]
    fn the_full_vr_mode_icons_ignore_the_bindings_but_in_the_menus() {
        let mode = Settings { mod_manual_reload: true, mod_controller_icons: true, ..Settings::default() };
        let rebound = Settings { bind_square: "a".into(), bind_r1: "y".into(), dpad_shift: "menu".into(), ..mode.clone() };
        assert_eq!(mode.pak_inputs(), rebound.pak_inputs());
        assert!(mode.icons_spec().contains("r1=x") && mode.icons_spec().ends_with(";rstick"));
        assert!(mode.icons_spec().contains(",menucross=a,menucircle=x;"));
        assert_ne!(mode.icons_spec(), Settings::default().icons_spec());
        // The menus' cross and circle are the bound ones, as the emulator plays them there.
        let menus = Settings { bind_cross: "b".into(), bind_circle: "y".into(), ..mode.clone() };
        assert!(menus.icons_spec().contains("cross=a,") && menus.icons_spec().contains(",menucross=b,menucircle=y;"));
    }

    #[test]
    fn the_gun_hand_reaches_the_emulator_only_with_the_mode() {
        let hand = |s: &Settings| env_map(s)["SHADPS4_XR_PAD_HAND"].clone();
        assert_eq!(Settings::default().gun_hand, "right");
        assert_eq!(hand(&Settings::default()), "right");
        let left = Settings { mod_manual_reload: true, gun_hand: "left".into(), ..Settings::default() };
        assert_eq!(hand(&left), "left");
        // Without the mode the gun is in the right hand, as the game's Aim is played.
        assert_eq!(hand(&Settings { mod_manual_reload: false, ..left.clone() }), "right");
        // A warm-up round has no headset controllers.
        let warm: std::collections::HashMap<_, _> = left.warmup_environment("w.txt").into_iter().collect();
        assert_eq!(warm["SHADPS4_XR_PAD_HAND"], "right");
        assert!(Settings { gun_hand: "both".into(), ..Settings::default() }.normalized().is_err());
        assert_eq!(Settings::from_stored(&json!({"gunHand": "left"})).gun_hand, "left");
        assert_eq!(Settings::from_stored(&json!({"gunHand": "up"})).gun_hand, "right");
    }

    #[test]
    fn a_left_gun_hand_mirrors_the_full_vr_icons() {
        let right = Settings { mod_manual_reload: true, mod_controller_icons: true, ..Settings::default() };
        let left = Settings { gun_hand: "left".into(), ..right.clone() };
        let spec = |s: &Settings| -> std::collections::HashMap<String, String> {
            let (bindings, shift) = s.icons_spec().split_once(';').map(|(b, s)| (b.to_string(), s.to_string())).unwrap();
            let mut m: std::collections::HashMap<String, String> =
                bindings.split(',').filter_map(|b| b.split_once('=')).map(|(k, v)| (k.into(), v.into())).collect();
            m.insert("shift".into(), shift);
            m
        };
        let (r, l) = (spec(&right), spec(&left));
        // Each input is its twin on the other controller; the menu button and the menus stay.
        let twin = |i: &str| -> String {
            match i {
                "a" => "x".into(),
                "b" => "y".into(),
                "x" => "a".into(),
                "y" => "b".into(),
                "menu" => "menu".into(),
                other if other.starts_with('l') => format!("r{}", &other[1..]),
                other if other.starts_with('r') => format!("l{}", &other[1..]),
                other => other.into(),
            }
        };
        assert_eq!(r.len(), l.len());
        for (button, input) in &r {
            if button.starts_with("menu") {
                assert_eq!(&l[button], input, "{button}");
            } else {
                assert_eq!(l[button], twin(input), "{button}");
            }
        }
        // Fire on the left trigger, interact on the right grip, crouch on the left stick down.
        assert_eq!((l["r2"].as_str(), l["interact"].as_str(), l["circle"].as_str()), ("ltrigger", "rgrip", "lstickdown"));
        assert_ne!(left.pak_inputs(), right.pak_inputs());
        // Without the mode the hand changes nothing.
        let plain = Settings { mod_controller_icons: true, ..Settings::default() };
        assert_eq!(plain.icons_spec(), Settings { gun_hand: "left".into(), ..plain.clone() }.icons_spec());
    }

    #[test]
    fn server_selection_and_pak_inputs() {
        let s = Settings { use_private_server: true, private_server: "my-host.example".into(), ..Settings::default() };
        assert_eq!(s.server(), "my-host.example");
        assert_eq!(s.pak_inputs().last().unwrap(), "--server=my-host.example");
        let s = Settings { use_private_server: false, private_server: "10.0.0.2".into(), ..Settings::default() };
        assert_eq!(s.server(), default_server());
        assert_eq!(
            s.pak_inputs().iter().any(|v| v.starts_with("--server")),
            default_server() != LOCAL_SERVER
        );
    }

    #[test]
    fn validation() {
        let bad = Settings { private_server: "a b".into(), ..Settings::default() };
        assert_eq!(bad.normalized().unwrap_err().code, "invalid_input");
        let bad = Settings { use_private_server: true, ..Settings::default() };
        assert!(bad.normalized().is_err());
        let bad = Settings { grip_forward: 0.9, ..Settings::default() };
        assert!(bad.normalized().is_err());
        let bad = Settings { grip_pitch: 91.0, ..Settings::default() };
        assert!(bad.normalized().is_err());
        let bad = Settings { frame_rate: "75".into(), ..Settings::default() };
        assert!(bad.normalized().is_err());
        for bad in [49.0, 121.0, f64::NAN] {
            assert!(Settings { brightness: bad, ..Settings::default() }.normalized().is_err(), "{bad}");
        }
        let ok = Settings { private_server: "  203.0.113.4 ".into(), ..Settings::default() }.normalized().unwrap();
        assert_eq!(ok.private_server, "203.0.113.4");
    }

    #[test]
    fn stored_values_fall_back_one_by_one() {
        let s = Settings::from_stored(&json!({
            "frameRate": "120",
            "pixelDensity": "9.9",
            "sharpness": 2,
            "brightness": 40,
            "gripUp": 0.1,
            "unknown": true
        }));
        assert_eq!(s.frame_rate, "120");
        assert_eq!(s.pixel_density, "1.0");
        assert_eq!(s.sharpness, 0.0);
        assert_eq!(s.brightness, 100.0);
        assert_eq!(Settings::from_stored(&json!({"brightness": 60})).brightness, 60.0);
        assert_eq!(s.grip_up, 0.1);
        assert_eq!(Settings::from_stored(&json!("garbage")), Settings::default());
    }

    #[test]
    fn stored_private_server_survives_loading() {
        let s = Settings::from_stored(&json!({"usePrivateServer": true, "privateServer": "127.0.0.1"}));
        assert!(s.use_private_server);
        assert_eq!(s.server(), "127.0.0.1");
        let s = Settings::from_stored(&json!({"usePrivateServer": true, "privateServer": "10.0.0.2", "frameRate": "75"}));
        assert!(s.use_private_server);
        assert_eq!((s.server().as_str(), s.frame_rate.as_str()), ("10.0.0.2", "90"));
    }

    #[test]
    fn audio_devices() {
        assert_eq!(Settings { microphone: "off".into(), ..Settings::default() }.mic_device(), "None");
        assert_eq!(Settings::default().mic_device(), "Default Device");
        assert_eq!(Settings::default().output_device(), "Default Device");
        assert_eq!(Settings { microphone: "Headset Mic".into(), ..Settings::default() }.mic_device(), "Headset Mic");
    }
}
