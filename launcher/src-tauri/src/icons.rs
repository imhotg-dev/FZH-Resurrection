//! The mod that shows the headset controllers' buttons where the game shows PlayStation ones: the
//! game's own button textures, read from the player's pak, with their pixels replaced by the icon of
//! the input each button is bound to (`tools/controller-icons.py` draws the icons). They go into the
//! mod pak under the names they have in the game pak, which the game then loads instead.
//!
//! The textures are uncompressed, one mip, 32 bits a pixel, and their pixels are stored as the
//! PS4 lays them out for its GPU: in tiles of 8x8, each in the order `tiled_index` gives.

use crate::pak;
use flate2::read::ZlibDecoder;
use std::collections::HashMap;
use std::fs::File;
use std::io::Read;
use std::path::Path;

const ICONS: &[u8] = include_bytes!("../assets/controller-icons.bin");
const MAGIC: &[u8] = b"FZHICON1";
const PIXEL_FORMAT: &[u8] = b"PF_B8G8R8A8\0";

const FIRST_CONTACT: &str = "Firewall/Content/FirstContact/Art/UI/Global/Textures/";
const MAIN: &str = "Firewall/Content/Main/Art/UI/Textures/";

/// What a texture shows: a gamepad button, the same in the menus, the interact prompt's button,
/// the directional buttons, or the down one alone.
#[derive(Clone, Copy)]
enum Shows {
    Button(&'static str),
    Menu(&'static str),
    Interact,
    Dpad,
    DpadDown,
}

/// The game's textures replaced: folder, name, the style of the icon and what it shows.
const TARGETS: &[(&str, &str, &str, Shows)] = &[
    (FIRST_CONTACT, "T_PlayStation_Cross_Button_256", "menu", Shows::Menu("cross")),
    (FIRST_CONTACT, "T_PlayStation_Cross_Button_Select_256", "menu-select", Shows::Menu("cross")),
    (FIRST_CONTACT, "T_PlayStation_Circle_Button_256", "menu", Shows::Menu("circle")),
    (FIRST_CONTACT, "T_PlayStation_Circle_Button_Select_256", "menu-select", Shows::Menu("circle")),
    (MAIN, "Icons/Interact/Playstation4/T_InteractPS4X_01_01_Icon", "interact", Shows::Interact),
    (MAIN, "Icons/Locator/Controllers/Dualshock/T_Dualshock_Cross_01_Icon", "hud", Shows::Button("cross")),
    (MAIN, "Icons/Locator/Controllers/Dualshock/T_Dualshock_Circle_01_Icon", "hud", Shows::Button("circle")),
    (MAIN, "Icons/Locator/Controllers/Dualshock/T_Dualshock_Square_01_Icon", "hud", Shows::Button("square")),
    (MAIN, "Icons/Locator/Controllers/Dualshock/T_Dualshock_Triangle_01_Icon", "hud", Shows::Button("triangle")),
    (MAIN, "WeaponHUD/T_L1_01_ui", "label", Shows::Button("l1")),
    (MAIN, "WeaponHUD/T_L2_01_ui", "label", Shows::Button("l2")),
    (MAIN, "Icons/SpectateIcons/FW_Spectator-Cam_Parts-Button_D-Pad", "dpad", Shows::Dpad),
    (MAIN, "Icons/SpectateIcons/T_DPad_Right_01", "dpad-right", Shows::Dpad),
    (MAIN, "Icons/SpectateIcons/T_DPad_Down_01", "dpad-down", Shows::DpadDown),
];

struct Icon {
    width: usize,
    packed: &'static [u8],
}

/// The icons of `controller-icons.bin` by name ("<style>/<input>").
fn icons() -> HashMap<&'static str, Icon> {
    let mut out = HashMap::new();
    let Some(mut rest) = ICONS.strip_prefix(MAGIC) else { return out };
    let take = |rest: &mut &'static [u8], n: usize| -> Option<&'static [u8]> {
        let (head, tail) = rest.split_at_checked(n)?;
        *rest = tail;
        Some(head)
    };
    let Some(count) = take(&mut rest, 4).map(|b| u32::from_le_bytes(b.try_into().unwrap())) else { return out };
    for _ in 0..count {
        let read = (|| {
            let name_len = take(&mut rest, 1)?[0] as usize;
            let name = std::str::from_utf8(take(&mut rest, name_len)?).ok()?;
            let width = u16::from_le_bytes(take(&mut rest, 2)?.try_into().unwrap()) as usize;
            let len = u32::from_le_bytes(take(&mut rest, 4)?.try_into().unwrap()) as usize;
            Some((name, Icon { width, packed: take(&mut rest, len)? }))
        })();
        let Some((name, icon)) = read else { break };
        out.insert(name, icon);
    }
    out
}

/// Where the pixel of column `x`, row `y` is among the stored pixels of a texture `width` wide.
fn tiled_index(x: usize, y: usize, width: usize) -> usize {
    let bit = |v: usize, i: usize| (v >> i) & 1;
    let within = bit(x, 0) | bit(y, 0) << 1 | bit(x, 1) << 2 | bit(y, 1) << 3 | bit(x, 2) << 4 | bit(y, 2) << 5;
    ((y / 8) * (width / 8) + x / 8) * 64 + within
}

/// The rows of a square picture, four bytes a pixel, in the order the game stores them.
fn tiled(rows: &[u8], width: usize) -> Vec<u8> {
    let mut out = vec![0u8; rows.len()];
    for y in 0..width {
        for x in 0..width {
            let (from, to) = ((y * width + x) * 4, tiled_index(x, y, width) * 4);
            out[to..to + 4].copy_from_slice(&rows[from..from + 4]);
        }
    }
    out
}

/// The range of the pixels in the texture's `.uexp`, when it is a texture as the icons expect:
/// square, `width` wide, one mip of 32 bits a pixel stored in the file itself.
fn pixels(uexp: &[u8], width: usize) -> Option<std::ops::Range<usize>> {
    let at = uexp.windows(PIXEL_FORMAT.len()).position(|w| w == PIXEL_FORMAT)?;
    let int = |from: usize| Some(i32::from_le_bytes(uexp.get(from..from + 4)?.try_into().unwrap()));
    // SizeX, SizeY and NumSlices come before the format's name and its length.
    let sizes = at.checked_sub(16)?;
    let after = at + PIXEL_FORMAT.len();
    let (mips, size) = (int(after + 4)?, int(after + 20)?);
    let start = after + 32;
    let len = width * width * 4;
    let fits = int(sizes)? as usize == width && int(sizes + 4)? as usize == width && mips == 1 && size as usize == len;
    (fits && width % 8 == 0 && start + len <= uexp.len()).then_some(start..start + len)
}

/// The icon's pixels, rows of four bytes a pixel, and its width.
fn picture(icon: &Icon) -> Option<(Vec<u8>, usize)> {
    let len = icon.width * icon.width * 4;
    let mut rows = Vec::with_capacity(len);
    ZlibDecoder::new(icon.packed).take(len as u64 + 1).read_to_end(&mut rows).ok()?;
    (rows.len() == len).then_some((rows, icon.width))
}

/// A picture half as wide: each pixel the four it covers, their colours weighted by their alpha.
fn halved(rows: &[u8], width: usize) -> Vec<u8> {
    let half = width / 2;
    let mut out = vec![0u8; half * half * 4];
    for y in 0..half {
        for x in 0..half {
            let at = |dx: usize, dy: usize| ((2 * y + dy) * width + 2 * x + dx) * 4;
            let four = [at(0, 0), at(1, 0), at(0, 1), at(1, 1)];
            let alpha: u32 = four.iter().map(|&p| rows[p + 3] as u32).sum();
            let to = (y * half + x) * 4;
            for c in 0..3 {
                let sum: u32 = four.iter().map(|&p| rows[p + c] as u32 * rows[p + 3] as u32).sum();
                out[to + c] = if alpha == 0 { 0 } else { ((sum + alpha / 2) / alpha) as u8 };
            }
            out[to + 3] = ((alpha + 2) / 4) as u8;
        }
    }
    out
}

/// The picture of the icon named "<style>/<input>": the file's own, or for a directional-button
/// style without that input, the HUD's button at half its size.
fn picture_of(icons: &HashMap<&'static str, Icon>, name: &str) -> Option<(Vec<u8>, usize)> {
    if let Some(icon) = icons.get(name) {
        return picture(icon);
    }
    let (style, input) = name.split_once('/')?;
    if !style.starts_with("dpad") {
        return None;
    }
    let (rows, width) = picture(icons.get(format!("hud/{input}").as_str())?)?;
    Some((halved(&rows, width), width / 2))
}

/// `uexp` with the pixels of the picture, or none when the texture is not as expected.
fn replaced(uexp: &[u8], rows: &[u8], width: usize) -> Option<Vec<u8>> {
    let range = pixels(uexp, width)?;
    if rows.len() != range.len() {
        return None;
    }
    let mut out = uexp.to_vec();
    out[range].copy_from_slice(&tiled(rows, width));
    Some(out)
}

/// The icon of each texture for `spec` ("<button>=<input>,...;<shift input>", as
/// `Settings::icons_spec` writes it): the texture's name in the pak without its extension, and the
/// name of the icon. Among the bindings, "dpaddown=<input>" gives d-pad down an input of its own,
/// "interact=<input>" the interact prompt, and "menucross=" / "menucircle=" the menus' buttons; each
/// falls back to the plain binding. A button bound to nothing keeps the game's own picture.
fn chosen(spec: &str) -> Vec<(String, String)> {
    let (bindings, shift) = spec.split_once(';').unwrap_or((spec, ""));
    let bound: HashMap<&str, &str> = bindings.split(',').filter_map(|b| b.split_once('=')).collect();
    TARGETS
        .iter()
        .filter_map(|(folder, name, style, shows)| {
            let input = match shows {
                Shows::Button(button) => *bound.get(button)?,
                Shows::Menu(button) => *bound.get(format!("menu{button}").as_str()).or_else(|| bound.get(button))?,
                Shows::Interact => *bound.get("interact").or_else(|| bound.get("cross"))?,
                Shows::Dpad => shift,
                Shows::DpadDown => bound.get("dpaddown").copied().unwrap_or(shift),
            };
            (!input.is_empty() && input != "none").then(|| (format!("{folder}{name}"), format!("{style}/{input}")))
        })
        .collect()
}

/// The files the mod pak gets for `spec`: each texture's `.uasset` as it is and its `.uexp` with the
/// icon's pixels. A texture the game pak does not have, or has in another form, is left out.
pub fn files(game_pak: &Path, spec: &str) -> Result<Vec<(String, Vec<u8>)>, String> {
    let wanted = chosen(spec);
    if wanted.is_empty() {
        return Ok(Vec::new());
    }
    let icons = icons();
    let mut f = File::open(game_pak).map_err(|e| format!("{}: {e}", game_pak.display()))?;
    let entries = pak::read_index(&mut f)?;
    let mut read = |name: &str| -> Option<Vec<u8>> {
        let entry = entries.iter().find(|e| e.name == name)?;
        pak::entry_data(&mut f, entry).ok()
    };
    let mut out = Vec::new();
    for (texture, icon) in wanted {
        let Some((rows, width)) = picture_of(&icons, &icon) else { continue };
        let (asset, data) = (format!("{texture}.uasset"), format!("{texture}.uexp"));
        let (Some(header), Some(uexp)) = (read(&asset), read(&data)) else { continue };
        let Some(uexp) = replaced(&uexp, &rows, width) else { continue };
        out.push((asset, header));
        out.push((data, uexp));
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    const DEFAULTS: &str = "cross=a,circle=x,square=b,triangle=y,l1=lgrip,r1=rgrip,l2=ltrigger,r2=rtrigger,l3=lstick,r3=rstick,options=menu;rgrip";

    /// A texture's `.uexp` as the game has it, around `pixels`.
    fn texture(width: i32, mips: i32, pixels: &[u8]) -> Vec<u8> {
        let mut t = vec![7u8; 40];
        for v in [width, width, 1, PIXEL_FORMAT.len() as i32] {
            t.extend_from_slice(&v.to_le_bytes());
        }
        t.extend_from_slice(PIXEL_FORMAT);
        for v in [0, mips, 1, 0x48, pixels.len() as i32, pixels.len() as i32] {
            t.extend_from_slice(&v.to_le_bytes());
        }
        t.extend_from_slice(&1125i64.to_le_bytes());
        t.extend_from_slice(pixels);
        t.extend_from_slice(&[9u8; 28]);
        t
    }

    #[test]
    fn every_icon_of_the_file_reads_and_every_target_has_its_icons() {
        let all = icons();
        assert_eq!(all.len(), 77);
        for (name, icon) in &all {
            let mut rows = Vec::new();
            ZlibDecoder::new(icon.packed).read_to_end(&mut rows).unwrap();
            assert_eq!(rows.len(), icon.width * icon.width * 4, "{name}");
        }
        let inputs = ["a", "b", "x", "y", "lgrip", "rgrip", "ltrigger", "rtrigger", "lstick", "rstick", "menu", "rstickdown", "rstickup"];
        for (_, _, style, shows) in TARGETS {
            let names: &[&str] = match shows {
                Shows::Button(_) | Shows::Menu(_) | Shows::Interact => &inputs,
                Shows::Dpad | Shows::DpadDown => &["rgrip", "lgrip", "menu", "rstick"],
            };
            for input in names {
                assert!(all.contains_key(format!("{style}/{input}").as_str()), "{style}/{input}");
            }
        }
    }

    #[test]
    fn a_directional_style_without_the_input_takes_the_hud_button_at_half_size() {
        let all = icons();
        let (own, width) = picture_of(&all, "dpad-down/rgrip").unwrap();
        assert_eq!((own.len(), width), (128 * 128 * 4, 128));
        let (a, width) = picture_of(&all, "dpad-down/a").unwrap();
        let (hud, _) = picture(&all["hud/a"]).unwrap();
        assert_eq!((a.len(), width, a), (128 * 128 * 4, 128, halved(&hud, 256)));
        assert!(picture_of(&all, "label/pedal").is_none() && picture_of(&all, "menu/none").is_none());
        // Four pixels to one: colour weighted by alpha, alpha the mean.
        let rows = [10, 20, 30, 255, 0, 0, 0, 0, 30, 40, 50, 255, 99, 99, 99, 0];
        assert_eq!(halved(&rows, 2), vec![20, 30, 40, 128]);
    }

    #[test]
    fn the_stored_order_is_tiles_of_eight() {
        // The first tile: x0 y0 x1 y1 x2 y2, lowest bit first.
        assert_eq!((tiled_index(0, 0, 16), tiled_index(1, 0, 16), tiled_index(0, 1, 16), tiled_index(2, 0, 16)), (0, 1, 2, 4));
        assert_eq!((tiled_index(7, 7, 16), tiled_index(8, 0, 16), tiled_index(0, 8, 16), tiled_index(15, 15, 16)), (63, 64, 128, 255));
        // Every pixel has a place of its own.
        let rows: Vec<u8> = (0..16 * 16u32).flat_map(|i| i.to_le_bytes()).collect();
        let stored = tiled(&rows, 16);
        let mut seen: Vec<u32> = stored.chunks(4).map(|c| u32::from_le_bytes(c.try_into().unwrap())).collect();
        assert_eq!(seen[2], 16, "the third stored pixel is the first of the second row");
        seen.sort_unstable();
        assert_eq!(seen, (0..256).collect::<Vec<u32>>());
    }

    #[test]
    fn only_the_pixels_of_a_fitting_texture_change() {
        let all = icons();
        let (rows, width) = picture(&all["menu/a"]).unwrap();
        let len = width * width * 4;
        let before = texture(width as i32, 1, &vec![0x33u8; len]);
        let after = replaced(&before, &rows, width).unwrap();
        let range = pixels(&before, width).unwrap();
        assert_eq!(after.len(), before.len());
        assert_eq!((&after[..range.start], &after[range.end..]), (&before[..range.start], &before[range.end..]));
        assert_ne!(after[range.clone()], before[range]);
        // Another size, more mips, or pixels kept elsewhere: left as it is.
        assert!(replaced(&texture(128, 1, &vec![0u8; 128 * 128 * 4]), &rows, width).is_none());
        assert!(replaced(&texture(width as i32, 2, &vec![0u8; len]), &rows, width).is_none());
        assert!(replaced(&texture(width as i32, 1, &vec![0u8; len - 4]), &rows, width).is_none());
        assert!(replaced(b"not a texture", &rows, width).is_none());
    }

    #[test]
    fn the_icons_follow_the_bindings() {
        let of = |spec: &str| -> HashMap<String, String> {
            chosen(spec).into_iter().map(|(t, i)| (t.rsplit('/').next().unwrap().to_string(), i)).collect()
        };
        let d = of(DEFAULTS);
        assert_eq!(d.len(), TARGETS.len());
        assert_eq!((d["T_PlayStation_Cross_Button_256"].as_str(), d["T_PlayStation_Circle_Button_Select_256"].as_str()), ("menu/a", "menu-select/x"));
        assert_eq!((d["T_L1_01_ui"].as_str(), d["T_DPad_Right_01"].as_str()), ("label/lgrip", "dpad-right/rgrip"));
        let swapped = of("cross=b,circle=none,square=a,l1=y;menu");
        assert_eq!((swapped["T_InteractPS4X_01_01_Icon"].as_str(), swapped["T_L1_01_ui"].as_str()), ("interact/b", "label/y"));
        assert_eq!(swapped["FW_Spectator-Cam_Parts-Button_D-Pad"], "dpad/menu");
        // Bound to nothing or not named: the game's own picture stays.
        assert!(!swapped.contains_key("T_PlayStation_Circle_Button_256") && !swapped.contains_key("T_L2_01_ui"));
        assert!(of("").is_empty());
        // The menus and the interact prompt may have inputs of their own.
        let own = of("cross=a,circle=rstick,interact=lgrip,menucircle=x;rstick");
        assert_eq!((own["T_InteractPS4X_01_01_Icon"].as_str(), own["T_Dualshock_Cross_01_Icon"].as_str()), ("interact/lgrip", "hud/a"));
        assert_eq!((own["T_PlayStation_Circle_Button_256"].as_str(), own["T_Dualshock_Circle_01_Icon"].as_str()), ("menu/x", "hud/rstick"));
        assert_eq!(own["T_PlayStation_Cross_Button_256"], "menu/a");
    }

    #[test]
    fn the_full_vr_mode_has_icons_of_its_own() {
        let of = |spec: &str| -> HashMap<String, String> {
            chosen(spec).into_iter().map(|(t, i)| (t.rsplit('/').next().unwrap().to_string(), i)).collect()
        };
        let mode = crate::settings::Settings { mod_manual_reload: true, ..Default::default() }.icons_spec();
        let m = of(&mode);
        // In a match: crouch on the stick, interacting with the free hand's grip, equipment on it.
        assert_eq!((m["T_Dualshock_Circle_01_Icon"].as_str(), m["T_InteractPS4X_01_01_Icon"].as_str()), ("hud/rstickdown", "interact/lgrip"));
        assert_eq!((m["T_L1_01_ui"].as_str(), m["T_L2_01_ui"].as_str()), ("label/lgrip", "label/lgrip"));
        assert_eq!((m["T_Dualshock_Cross_01_Icon"].as_str(), m["T_Dualshock_Triangle_01_Icon"].as_str()), ("hud/a", "hud/y"));
        assert_eq!(m["FW_Spectator-Cam_Parts-Button_D-Pad"], "dpad/rstick");
        // The menus keep the bindings, as the emulator does there.
        assert_eq!((m["T_PlayStation_Circle_Button_256"].as_str(), m["T_PlayStation_Cross_Button_Select_256"].as_str()), ("menu/x", "menu-select/a"));
        // D-pad down is A in the death cam: the HUD's A at half size.
        assert_eq!(m["T_DPad_Down_01"], "dpad-down/a");
        assert_eq!(m.len(), TARGETS.len());
        let all = icons();
        assert!(m.values().all(|i| picture_of(&all, i).is_some()));
        // Without the mode the bindings decide, d-pad down with the others.
        assert_eq!(of(DEFAULTS)["T_DPad_Down_01"], "dpad-down/rgrip");
    }

    /// The icons alone in a pak, the full VR mode's unless `FZH_MOD_ICONS` gives a spec, from the
    /// game pak of a real dump: for a bench run that builds its own mod pak, as a second pak in the
    /// same folder (the game loads every pak there).
    ///
    ///   set FZH_MOD_GAME_PAK=<...\firewall\content\paks\firewall-ps4.pak>
    ///   set FZH_MOD_OUT=<...\CUSA11182-mods\firewall\content\paks\zz-fzh-icons_P.pak>
    ///   cargo test --lib live_icons_alone -- --ignored
    #[test]
    #[ignore]
    fn live_icons_alone() {
        let game_pak = std::path::PathBuf::from(std::env::var("FZH_MOD_GAME_PAK").expect("set FZH_MOD_GAME_PAK"));
        let out = std::env::var("FZH_MOD_OUT").expect("set FZH_MOD_OUT");
        let spec = std::env::var("FZH_MOD_ICONS")
            .unwrap_or_else(|_| crate::settings::Settings { mod_manual_reload: true, ..Default::default() }.icons_spec());
        let files = files(&game_pak, &spec).unwrap();
        assert_eq!(files.len(), chosen(&spec).len() * 2, "every texture the spec names is replaced");
        std::fs::write(out, pak::write(&files)).unwrap();
    }
}
