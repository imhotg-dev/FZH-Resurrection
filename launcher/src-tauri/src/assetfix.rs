//! Fixes of the game's own data that go into the mod pak.
//!
//! The nerve gas mine shows the proximity mine's picture in the loadout: its blueprint names that
//! texture, though the game has one made for it (the nerve gas grenade, which cannot be bought,
//! uses it). The blueprint is read from the player's pak and its reference is pointed at that
//! texture.
//!
//! A cooked package refers to another object through two entries of its name table: the object's
//! name and its package's path. Both are replaced by the entries of a package that already
//! refers to the wanted object (the stored hashes come with them), and every offset of the header
//! that lies after the name table moves by the difference in size. The `.uexp` does not change.
//!
//! Tracers reach what a shot hit together with the hit, not a third of a second later at 25 m
//! (#24). A shot is a line trace; its tracer is a particle that flies at the default of the
//! particle system's `TracerSpeed` parameter (the game never sets it), 80 m/s, and that the game
//! lets live (distance - TracerLength / 2) / TracerSpeed - 0.03 s, spawning none under 0.03 s.
//! Both speeds become `TRACER_SPEED`, and a TracerLength of -0.06 * `TRACER_SPEED` makes that life
//! distance / speed: the tracer ends where the shot hit.
//!
//! Containment keeps the pixel density of the settings (#21). Its level blueprint runs the console
//! command `vr.pixelDensity 1.0` when the map starts, which outranks the ini value and stays for
//! the rest of the session. The command becomes one of the same length that the other maps run.

use crate::pak;
use std::fs::File;
use std::path::Path;

const EQUIPMENT: &str = "Firewall/Content/Main/Blueprints/Equipment/";

/// Blueprint, the texture it names, the texture it should name, and a blueprint that names that one.
const RETARGETS: &[(&str, &str, &str, &str)] = &[(
    "MineNerveGas/BP_Equipment_MineNerveGas",
    "T_Equipment_MineProximity",
    "NerveTrap_01",
    "GrenadeNerveGas/BP_Equipment_GrenadeNerveGas",
)];

/// The tracers' speed in cm/s; the game's is 8000.
const TRACER_SPEED: f32 = 40000.0;
const TRACER_LENGTH: f32 = -0.06 * TRACER_SPEED;

/// A `.uexp`, its size, and the floats to change in it: offset, the game's value, the new one.
type FloatPatch = (&'static str, usize, &'static [(usize, f32, f32)]);

const FLOAT_PATCHES: &[FloatPatch] = &[
    (
        "Firewall/Content/Main/Blueprints/Weapons/Global/BP_AmmoType_Base.uexp",
        179,
        &[(134, 8000.0, TRACER_SPEED), (163, 100.0, TRACER_LENGTH)],
    ),
    (
        "Firewall/Content/Sandbox/Art/Effects/Weapons/Global/Particles/P_Rifle_Tracer_SND.uexp",
        7620,
        &[(382, 8000.0, TRACER_SPEED), (6886, 8000.0, TRACER_SPEED)],
    ),
];

/// A `.uexp`, its size, an offset, the game's bytes there and the ones that replace them.
type BytePatch = (&'static str, usize, usize, &'static [u8], &'static [u8]);

const BYTE_PATCHES: &[BytePatch] = &[(
    "Firewall/Content/Main/Levels/Containment/L_Containment.uexp",
    352529,
    6273,
    b"vr.pixelDensity 1.0\0",
    b"r.Streaming.Boost 1\0",
)];

const EXPORT_ENTRY: usize = 104;
const EXPORT_SERIAL_OFFSET: usize = 36;

fn i32_at(d: &[u8], at: usize) -> Option<i32> {
    Some(i32::from_le_bytes(d.get(at..at.checked_add(4)?)?.try_into().ok()?))
}

fn i64_at(d: &[u8], at: usize) -> Option<i64> {
    Some(i64::from_le_bytes(d.get(at..at.checked_add(8)?)?.try_into().ok()?))
}

fn count_at(d: &[u8], at: usize) -> Option<usize> {
    usize::try_from(i32_at(d, at)?).ok()
}

/// The bytes a string takes after its length: `n` of them, or twice `-n` when it is UTF-16.
fn string_bytes(n: i32) -> Option<usize> {
    usize::try_from(if n >= 0 { i64::from(n) } else { -2 * i64::from(n) }).ok()
}

struct Layout {
    /// Where the header keeps an offset into itself, and whether it is 64 bits wide.
    offsets: Vec<(usize, bool)>,
    name_count: usize,
    names: usize,
    export_count: usize,
    exports_at: usize,
}

/// The package summary of an unversioned cooked package, as far as the name table.
fn layout(d: &[u8]) -> Option<Layout> {
    let mut o = 8;
    if i32_at(d, 4)? != -4 {
        o += 4;
    }
    o += 8;
    o += 4 + count_at(d, o)?.checked_mul(20)?;
    let mut offsets = vec![(o, false)];
    o += 4;
    o += 4 + string_bytes(i32_at(d, o)?)?;
    o += 4;
    let (name_count, names) = (count_at(d, o)?, count_at(d, o + 4)?);
    o += 8;
    offsets.push((o + 4, false));
    o += 8;
    let export_count = count_at(d, o)?;
    let exports_at = o + 4;
    offsets.extend([exports_at, o + 12, o + 16, o + 24, o + 28, o + 32].map(|at| (at, false)));
    o += 36 + 16;
    o += 4 + count_at(d, o)?.checked_mul(8)?;
    for _ in 0..2 {
        o += 10;
        o += 4 + string_bytes(i32_at(d, o)?)?;
    }
    o += 4;
    // Compressed chunks and additional packages: none in a cooked package.
    if i32_at(d, o)? != 0 || i32_at(d, o + 8)? != 0 {
        return None;
    }
    o += 12;
    offsets.extend([(o, false), (o + 4, true), (o + 12, false)]);
    o += 16;
    o += 4 + count_at(d, o)?.checked_mul(4)?;
    offsets.push((o + 4, false));
    (o + 8 == names).then_some(Layout { offsets, name_count, names, export_count, exports_at })
}

/// Every name with its whole entry (length, text, hashes), and where the table ends.
fn names<'a>(d: &'a [u8], l: &Layout) -> Option<(Vec<(String, &'a [u8])>, usize)> {
    let mut out = Vec::with_capacity(l.name_count.min(4096));
    let mut o = l.names;
    for _ in 0..l.name_count {
        let n = i32_at(d, o)?;
        let size = 4 + string_bytes(n)? + 4;
        let raw = d.get(o..o.checked_add(size)?)?;
        // The names looked for here are single-byte ones; a UTF-16 name never matches.
        let text = if n > 0 { String::from_utf8_lossy(&raw[4..size - 4]).trim_end_matches('\0').to_string() } else { String::new() };
        out.push((text, raw));
        o += size;
    }
    Some((out, o))
}

/// `asset` with its reference to `old` (the object and the package of that name) pointing at `new`,
/// which `donor` refers to. `None` when either package is not as expected.
pub fn retarget(asset: &[u8], old: &str, new: &str, donor: &[u8]) -> Option<Vec<u8>> {
    let l = layout(asset)?;
    let (table, end) = names(asset, &l)?;
    let donor_layout = layout(donor)?;
    let (donor_table, _) = names(donor, &donor_layout)?;
    let old_package = format!("/{old}");
    let mut replaced = 0;
    let mut new_table = Vec::with_capacity(end - l.names);
    for (text, raw) in &table {
        let wanted = if text == old {
            Some(new.to_string())
        } else {
            text.strip_suffix(&old_package).map(|folder| format!("{folder}/{new}"))
        };
        match wanted {
            Some(wanted) => {
                new_table.extend_from_slice(donor_table.iter().find(|(t, _)| *t == wanted)?.1);
                replaced += 1;
            }
            None => new_table.extend_from_slice(raw),
        }
    }
    if replaced != 2 {
        return None;
    }
    let delta = i64::try_from(new_table.len()).ok()? - i64::try_from(end - l.names).ok()?;
    let mut out = Vec::with_capacity(asset.len() + new_table.len());
    out.extend_from_slice(&asset[..l.names]);
    out.extend_from_slice(&new_table);
    out.extend_from_slice(&asset[end..]);

    let after_names = i64::try_from(l.names).ok()?;
    let shift = |out: &mut Vec<u8>, at: usize, wide: bool, required: bool| -> Option<()> {
        let value = if wide { i64_at(out, at)? } else { i64::from(i32_at(out, at)?) };
        if value <= after_names {
            // An offset of zero is a table the package does not have.
            return (value == 0 && !required).then_some(());
        }
        let moved = value + delta;
        if wide {
            out[at..at + 8].copy_from_slice(&moved.to_le_bytes());
        } else {
            out[at..at + 4].copy_from_slice(&i32::try_from(moved).ok()?.to_le_bytes());
        }
        Some(())
    };
    for &(at, wide) in &l.offsets {
        shift(&mut out, at, wide, false)?;
    }
    let exports = count_at(&out, l.exports_at)?;
    for i in 0..l.export_count {
        shift(&mut out, exports + i * EXPORT_ENTRY + EXPORT_SERIAL_OFFSET, true, true)?;
    }
    Some(out)
}

/// `data` with the floats changed, or `None` when it is not the size or does not hold the values
/// it is expected to.
fn patch_floats(data: &[u8], size: usize, values: &[(usize, f32, f32)]) -> Option<Vec<u8>> {
    if data.len() != size {
        return None;
    }
    let mut out = data.to_vec();
    for &(at, old, new) in values {
        let slot = out.get_mut(at..at.checked_add(4)?)?;
        if *slot != old.to_le_bytes() {
            return None;
        }
        slot.copy_from_slice(&new.to_le_bytes());
    }
    Some(out)
}

/// `data` with `new` in place of `old` at `at`, or `None` when it is not the size or does not hold
/// the bytes it is expected to.
fn patch_bytes(data: &[u8], size: usize, at: usize, old: &[u8], new: &[u8]) -> Option<Vec<u8>> {
    if data.len() != size || old.len() != new.len() {
        return None;
    }
    let mut out = data.to_vec();
    let slot = out.get_mut(at..at.checked_add(old.len())?)?;
    if slot != old {
        return None;
    }
    slot.copy_from_slice(new);
    Some(out)
}

/// The files the mod pak gets: each fixed blueprint's `.uasset` and each patched `.uexp`. A file
/// the game pak does not have, or has in another form, is left out: the game then does what it
/// always did.
pub fn files(game_pak: &Path) -> Result<Vec<(String, Vec<u8>)>, String> {
    let mut f = File::open(game_pak).map_err(|e| format!("{}: {e}", game_pak.display()))?;
    let entries = pak::read_index(&mut f)?;
    let mut read = |name: &str| -> Option<Vec<u8>> {
        let entry = entries.iter().find(|e| e.name == name)?;
        pak::entry_data(&mut f, entry).ok()
    };
    let mut out = Vec::new();
    for (blueprint, old, new, donor) in RETARGETS {
        let name = format!("{EQUIPMENT}{blueprint}.uasset");
        let (Some(asset), Some(donor)) = (read(&name), read(&format!("{EQUIPMENT}{donor}.uasset"))) else { continue };
        if let Some(fixed) = retarget(&asset, old, new, &donor) {
            out.push((name, fixed));
        }
    }
    for (name, size, values) in FLOAT_PATCHES {
        if let Some(patched) = read(name).and_then(|data| patch_floats(&data, *size, values)) {
            out.push((name.to_string(), patched));
        }
    }
    for (name, size, at, old, new) in BYTE_PATCHES {
        if let Some(patched) = read(name).and_then(|data| patch_bytes(&data, *size, *at, old, new)) {
            out.push((name.to_string(), patched));
        }
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn name_entry(text: &str) -> Vec<u8> {
        let mut e = (text.len() as i32 + 1).to_le_bytes().to_vec();
        e.extend_from_slice(text.as_bytes());
        e.push(0);
        // Stand-ins for the two stored hashes, different for every name.
        e.extend_from_slice(&(text.len() as u16).to_le_bytes());
        e.extend_from_slice(&(text.bytes().map(u16::from).sum::<u16>()).to_le_bytes());
        e
    }

    /// A package of the game's shape: the summary, `names`, 28 bytes of imports, two exports whose
    /// data starts `at` bytes into the `.uexp`, and 8 bytes after them.
    fn package(names: &[&str], at: [i64; 2]) -> Vec<u8> {
        let table: Vec<u8> = names.iter().flat_map(|n| name_entry(n)).collect();
        const SUMMARY: usize = 193;
        let imports = SUMMARY + table.len();
        let exports = imports + 28;
        let depends = exports + 2 * EXPORT_ENTRY;
        let total = depends + 8;
        let mut d = Vec::new();
        d.extend_from_slice(&0x9E2A_83C1u32.to_le_bytes());
        for v in [-7i32, 0, 0, 0, 0, total as i32, 5] {
            d.extend_from_slice(&v.to_le_bytes());
        }
        d.extend_from_slice(b"None\0");
        for v in [i32::MIN, names.len() as i32, SUMMARY as i32, 0, 0, 2, exports as i32, 1, imports as i32, depends as i32, 0, 0, 0, 0] {
            d.extend_from_slice(&v.to_le_bytes());
        }
        d.extend_from_slice(&[7; 16]);
        for v in [1i32, 2, names.len() as i32] {
            d.extend_from_slice(&v.to_le_bytes());
        }
        d.extend_from_slice(&[0; 28]);
        for v in [0i32, 0, 730_950_440, 0, total as i32 - 4] {
            d.extend_from_slice(&v.to_le_bytes());
        }
        d.extend_from_slice(&(total as i64 + 900).to_le_bytes());
        for v in [0i32, 0, 9, total as i32 - 2] {
            d.extend_from_slice(&v.to_le_bytes());
        }
        assert_eq!(d.len(), SUMMARY);
        d.extend_from_slice(&table);
        d.extend_from_slice(&[0xAB; 28]);
        for offset in at {
            let mut e = vec![0xCD; EXPORT_ENTRY];
            e[EXPORT_SERIAL_OFFSET..EXPORT_SERIAL_OFFSET + 8].copy_from_slice(&(total as i64 + offset).to_le_bytes());
            d.extend_from_slice(&e);
        }
        d.extend_from_slice(&[0xEF; 8]);
        d
    }

    fn mine() -> Vec<u8> {
        package(&["None", "/Game/Icons/T_Mine", "Texture2D", "T_Mine", "/Script/Engine"], [0, 400])
    }

    #[test]
    fn renames_the_reference_and_moves_what_follows() {
        let donor = package(&["/Game/Icons/Gas_01", "Gas_01", "None"], [0, 10]);
        let fixed = retarget(&mine(), "T_Mine", "Gas_01", &donor).unwrap();
        // Built from the new names, every offset is where a package of that size has it.
        assert_eq!(fixed, package(&["None", "/Game/Icons/Gas_01", "Texture2D", "Gas_01", "/Script/Engine"], [0, 400]));
        assert_eq!(fixed.len(), mine().len());
        let longer = package(&["/Game/Icons/A_Much_Longer_Name", "A_Much_Longer_Name"], [0, 0]);
        let grown = retarget(&mine(), "T_Mine", "A_Much_Longer_Name", &longer).unwrap();
        assert_eq!(grown, package(&["None", "/Game/Icons/A_Much_Longer_Name", "Texture2D", "A_Much_Longer_Name", "/Script/Engine"], [0, 400]));
        assert_eq!(grown.len(), mine().len() + 2 * 12);
    }

    #[test]
    fn the_same_name_gives_the_same_package() {
        assert_eq!(retarget(&mine(), "T_Mine", "T_Mine", &mine()).unwrap(), mine());
    }

    #[test]
    fn leaves_alone_what_it_does_not_recognise() {
        let donor = package(&["/Game/Icons/Gas_01", "Gas_01"], [0, 0]);
        assert!(retarget(&mine(), "T_Other", "Gas_01", &donor).is_none());
        assert!(retarget(&mine(), "T_Mine", "Gas_02", &donor).is_none());
        let only_object = package(&["None", "T_Mine"], [0, 0]);
        assert!(retarget(&only_object, "T_Mine", "Gas_01", &donor).is_none());
        for cut in [0, 30, 120, 200, mine().len() - 150] {
            assert!(retarget(&mine()[..cut], "T_Mine", "Gas_01", &donor).is_none(), "cut at {cut}");
        }
        assert!(retarget(&mine(), "T_Mine", "Gas_01", &donor[..100]).is_none());
        let mut compressed = mine();
        compressed[153..157].copy_from_slice(&1i32.to_le_bytes());
        assert!(retarget(&compressed, "T_Mine", "Gas_01", &donor).is_none());
    }

    #[test]
    fn patches_only_the_expected_floats() {
        let mut data = vec![0u8; 16];
        data[4..8].copy_from_slice(&8000f32.to_le_bytes());
        data[12..16].copy_from_slice(&100f32.to_le_bytes());
        let values = [(4, 8000.0, 40000.0), (12, 100.0, -2400.0)];
        let patched = patch_floats(&data, 16, &values).unwrap();
        assert_eq!(&patched[4..8], &40000f32.to_le_bytes());
        assert_eq!(&patched[12..16], &(-2400f32).to_le_bytes());
        assert_eq!(patched[..4], data[..4]);
        assert_eq!(patched[8..12], data[8..12]);
        assert!(patch_floats(&data, 17, &values).is_none());
        assert!(patch_floats(&data[..15], 15, &values).is_none());
        assert!(patch_floats(&patched, 16, &values).is_none());
        assert!(patch_floats(&data, 16, &[(14, 0.0, 1.0)]).is_none());
    }

    #[test]
    fn patches_only_the_expected_bytes() {
        let data = b"..run a 1.0\0..".to_vec();
        let patched = patch_bytes(&data, 14, 2, b"run a 1.0\0", b"run b 2.5\0").unwrap();
        assert_eq!(patched, b"..run b 2.5\0..");
        assert!(patch_bytes(&data, 15, 2, b"run a 1.0\0", b"run b 2.5\0").is_none());
        assert!(patch_bytes(&data, 14, 3, b"run a 1.0\0", b"run b 2.5\0").is_none());
        assert!(patch_bytes(&data, 14, 2, b"run a 1.0\0", b"run b 2\0").is_none());
        assert!(patch_bytes(&data, 14, 10, b"0\0..more", b"1\0..more").is_none());
        assert!(patch_bytes(&patched, 14, 2, b"run a 1.0\0", b"run b 2.5\0").is_none());
        for (_, _, _, old, new) in BYTE_PATCHES {
            assert_eq!(old.len(), new.len());
        }
    }

    #[test]
    fn tracers_end_where_the_shot_hit() {
        // The game's life of a tracer, with the 0.01 s floor.
        let life = |distance: f32| ((distance - TRACER_LENGTH / 2.0) / TRACER_SPEED).max(0.01) - 0.03;
        for distance in [1200.0, 2500.0, 5000.0, 10000.0] {
            assert!((life(distance) * TRACER_SPEED - distance).abs() < 0.5, "{distance}");
        }
    }

    /// The fix on a real dump, not kept in the repository:
    ///
    ///   set FZH_MOD_GAME_PAK=<...\firewall\content\paks\firewall-ps4.pak>
    ///   cargo test --lib live_asset_fixes -- --ignored --nocapture
    #[test]
    #[ignore]
    fn live_asset_fixes() {
        let game_pak = std::path::PathBuf::from(std::env::var("FZH_MOD_GAME_PAK").expect("set FZH_MOD_GAME_PAK"));
        let fixed = files(&game_pak).unwrap();
        assert_eq!(fixed.len(), RETARGETS.len() + FLOAT_PATCHES.len() + BYTE_PATCHES.len());
        let (retargeted, patched) = fixed.split_at(RETARGETS.len());
        let (patched, replaced) = patched.split_at(FLOAT_PATCHES.len());
        for ((name, data), (patch_name, size, at, _, new)) in replaced.iter().zip(BYTE_PATCHES) {
            assert_eq!(name, patch_name);
            assert_eq!(data.len(), *size);
            assert_eq!(data[*at..*at + new.len()], **new);
            println!("{name}: {} bytes", data.len());
        }
        // The property each value belongs to: a float's tag is 25 bytes, a vector's 49.
        let tags: [&[(usize, &str)]; 2] = [&[(25, "TracerSpeed"), (25, "TracerLength")], &[(49, "MinOutput")]];
        for (((name, data), (patch_name, _, values)), tags) in patched.iter().zip(FLOAT_PATCHES).zip(tags) {
            assert_eq!(name, patch_name);
            let header = pak::read_files(&game_pak, &[name.replace(".uexp", ".uasset").as_str()]).unwrap().remove(0);
            let (table, _) = names(&header, &layout(&header).unwrap()).unwrap();
            for (&(at, _, new), &(tag, property)) in values.iter().zip(tags) {
                assert_eq!(table[i32_at(data, at - tag).unwrap() as usize].0, property);
                assert_eq!(data[at..at + 4], new.to_le_bytes());
            }
            println!("{name}: {} bytes", data.len());
        }
        for (name, data) in retargeted {
            let l = layout(data).unwrap();
            let (table, _) = names(data, &l).unwrap();
            println!("{name}: {} bytes", data.len());
            assert!(table.iter().any(|(t, _)| t == "NerveTrap_01"));
            assert!(!table.iter().any(|(t, _)| t.contains("T_Equipment_MineProximity")));
            assert_eq!(i32_at(data, l.offsets[0].0).unwrap() as usize, data.len());
        }
    }
}
