//! The shader list flow of the launcher (`shaderpack.rs`) with the real emulator in prepare mode,
//! on a data folder of its own; no server is involved. Ignored by default:
//!
//!   set FZH_SP_DATA=<data folder>                (run\user with config.json, game\CUSA11182 linked)
//!   set FZH_SP_EMULATOR=<shadps4.exe>
//!   set FZH_SP_LIST=<a list made with tools/shader-pack.py build ... --no-code>
//!   cargo test --test live_shaderpack -- --ignored --nocapture
//!
//! It never touches the launcher's own data folder. One run merges the list into the cache of the
//! data folder and translates the game's shaders into its store; a second run finds the pipelines
//! already present and the store whole.

use fzh_launcher_lib::error::Msg;
use fzh_launcher_lib::shaderpack;
use std::os::windows::process::CommandExt;
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::sync::atomic::AtomicBool;
use std::sync::Mutex;
use std::time::Instant;

fn var(name: &str) -> String {
    std::env::var(name).unwrap_or_else(|_| panic!("set {name}"))
}

#[test]
#[ignore]
fn live_shader_list() {
    let data = PathBuf::from(var("FZH_SP_DATA"));
    let emulator = PathBuf::from(var("FZH_SP_EMULATOR"));
    let list = shaderpack::open_list(&PathBuf::from(var("FZH_SP_LIST"))).expect("no list there");
    assert_eq!(list.problem, None);
    let run = data.join("run");
    let cache = run.join("user").join("cache").join("CUSA11182");
    let log_file = run.join("user").join("log").join("shad_log.txt");
    let eboot = data.join("game").join("CUSA11182").join("eboot.bin");
    let (cancel, child) = (AtomicBool::new(false), Mutex::new(None));
    let mut spawn = || {
        let _ = std::fs::remove_file(&log_file);
        let mut cmd = Command::new(&emulator);
        cmd.arg("-g").arg(&eboot).current_dir(&run).stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null());
        for (k, v) in [
            ("SHADPS4_VR", "1"),
            ("SHADPS4_OPENXR", "0"),
            ("SHADPS4_XR_WAIT", "0"),
            ("SHADPS4_XR_PAUSE", "0"),
            ("SHADPS4_XR_GAMEPAD_LAYOUT", "1"),
            ("SHADPS4_XR_PAD_HAND", "right"),
            ("SHADPS4_VR_PACE", "1"),
            ("SHADPS4_NATIVE_CLIP_DISTANCE", "1"),
            ("SHADPS4_TITLE_RESOLUTION", "title"),
            ("SHADPS4_PREPARE_SHADERS", "1"),
        ] {
            cmd.env(k, v);
        }
        cmd.creation_flags(0x0800_0000);
        cmd.spawn().map_err(|e| Msg::raw(e.to_string()))
    };
    let say = |m: Msg| println!("log: {}", m.message);
    let store = shaderpack::store_dir(&cache);
    let mut ctx = shaderpack::Ctx { cache: &cache, store: &store, log_file: &log_file, cancel: &cancel, child: &child, spawn: &mut spawn, log: &say };
    println!("list {}: {} pipelines", list.id, list.pipelines);
    let t = Instant::now();
    let mut last = 0;
    let added = shaderpack::apply(&mut ctx, Some(&list), &mut |pct| {
        if pct == 0 || pct >= last + 10 || pct >= 99 {
            println!("{:6.1} s  {pct}%", t.elapsed().as_secs_f64());
            last = pct;
        }
    })
    .unwrap();
    println!("prepared in {:.1} s: {added:?} pipelines added", t.elapsed().as_secs_f64());
    assert!(!shaderpack::import_dir(&cache).exists());
    assert!(shaderpack::store_complete(&store));
}
