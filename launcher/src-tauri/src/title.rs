//! The REBORN title: the game's two title pictures (the loading-screen logo and the "ZERO HOUR /
//! OPERATION" piece) replaced with this build's own, drawn by `tools/title/make_title.ps1`. Like
//! the controller icons (`icons.rs`) the textures are uncompressed, one mip, 32 bits a pixel, in the
//! PS4's 8x8 tiles; they go into the mod pak under their names in the game pak.

use crate::pak;
use flate2::read::ZlibDecoder;
use std::fs::File;
use std::io::Read;
use std::path::Path;

/// The input that asks for the REBORN title. It names the pictures' version: the mod pak is only
/// rebuilt when its inputs change, so a new picture needs a new name here (18 Dec: 70%, 3D).
pub const TITLE: &str = "--title=18dec-bolt2";

const PIXEL_FORMAT: &[u8] = b"PF_B8G8R8A8\0";
const FOLDER: &str = "Firewall/Content/Main/Art/UI/Textures/ElementImages/";

/// Texture name, width, height and its picture (BGRA rows, zlib).
const PICTURES: &[(&str, usize, usize, &[u8])] = &[
    ("T_FirewallLogoLoadingScreen_01", 1920, 1080, include_bytes!("../assets/title_loading.bgra.z")),
    ("T_FZH_Operation_Logo", 2048, 512, include_bytes!("../assets/title_operation.bgra.z")),
];

/// Where the pixel of column `x`, row `y` is among the stored pixels of a texture `width` wide.
fn tiled_index(x: usize, y: usize, width: usize) -> usize {
    let bit = |v: usize, i: usize| (v >> i) & 1;
    let within = bit(x, 0) | bit(y, 0) << 1 | bit(x, 1) << 2 | bit(y, 1) << 3 | bit(x, 2) << 4 | bit(y, 2) << 5;
    ((y / 8) * (width / 8) + x / 8) * 64 + within
}

/// The range of the pixels in the texture's `.uexp` when it is `width` by `height`, one mip of 32
/// bits a pixel stored in the file itself.
fn pixels(uexp: &[u8], width: usize, height: usize) -> Option<std::ops::Range<usize>> {
    let at = uexp.windows(PIXEL_FORMAT.len()).position(|w| w == PIXEL_FORMAT)?;
    let int = |from: usize| Some(i32::from_le_bytes(uexp.get(from..from + 4)?.try_into().unwrap()));
    let sizes = at.checked_sub(16)?;
    let after = at + PIXEL_FORMAT.len();
    let (mips, size) = (int(after + 4)?, int(after + 20)?);
    let start = after + 32;
    let len = width * height * 4;
    let fits = int(sizes)? as usize == width && int(sizes + 4)? as usize == height && mips == 1 && size as usize == len;
    (fits && width % 8 == 0 && height % 8 == 0 && start + len <= uexp.len()).then_some(start..start + len)
}

fn replaced(uexp: &[u8], width: usize, height: usize, packed: &[u8]) -> Option<Vec<u8>> {
    let range = pixels(uexp, width, height)?;
    let mut rows = Vec::with_capacity(range.len());
    ZlibDecoder::new(packed).take(range.len() as u64 + 1).read_to_end(&mut rows).ok()?;
    if rows.len() != range.len() {
        return None;
    }
    let mut out = uexp.to_vec();
    let px = &mut out[range];
    for y in 0..height {
        for x in 0..width {
            let (from, to) = ((y * width + x) * 4, tiled_index(x, y, width) * 4);
            px[to..to + 4].copy_from_slice(&rows[from..from + 4]);
        }
    }
    Some(out)
}

/// The files the mod pak gets for the REBORN title. A texture the game pak does not have, or has
/// in another form, is left as the game has it.
pub fn files(game_pak: &Path) -> Result<Vec<(String, Vec<u8>)>, String> {
    let mut f = File::open(game_pak).map_err(|e| format!("{}: {e}", game_pak.display()))?;
    let entries = pak::read_index(&mut f)?;
    let mut read = |name: &str| -> Option<Vec<u8>> {
        let entry = entries.iter().find(|e| e.name == name)?;
        pak::entry_data(&mut f, entry).ok()
    };
    let mut out = Vec::new();
    for (name, width, height, packed) in PICTURES {
        let (asset, data) = (format!("{FOLDER}{name}.uasset"), format!("{FOLDER}{name}.uexp"));
        let (Some(header), Some(uexp)) = (read(&asset), read(&data)) else { continue };
        let Some(uexp) = replaced(&uexp, *width, *height, packed) else { continue };
        out.push((asset, header));
        out.push((data, uexp));
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn pictures_unpack_to_their_size() {
        for (name, width, height, packed) in PICTURES {
            let mut rows = Vec::new();
            ZlibDecoder::new(*packed).read_to_end(&mut rows).unwrap();
            assert_eq!(rows.len(), width * height * 4, "{name}");
        }
    }

    #[test]
    fn replaces_pixels_of_a_matching_texture() {
        let (w, h) = (16usize, 8usize);
        let mut uexp = vec![0u8; 8];
        uexp.extend((w as i32).to_le_bytes());
        uexp.extend((h as i32).to_le_bytes());
        uexp.extend(1i32.to_le_bytes());
        uexp.extend(12i32.to_le_bytes());
        uexp.extend(PIXEL_FORMAT);
        uexp.extend([0u8; 4]);
        uexp.extend(1i32.to_le_bytes());
        uexp.extend([0u8; 12]);
        uexp.extend(((w * h * 4) as i32).to_le_bytes());
        uexp.extend([0u8; 8]);
        uexp.extend(vec![0u8; w * h * 4]);
        uexp.extend([9u8; 4]);
        let rows: Vec<u8> = (0..w * h * 4).map(|i| (i % 251) as u8).collect();
        let mut z = flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::fast());
        std::io::Write::write_all(&mut z, &rows).unwrap();
        let packed = z.finish().unwrap();
        let out = replaced(&uexp, w, h, &packed).expect("replaced");
        let range = pixels(&uexp, w, h).unwrap();
        let at = range.start + tiled_index(3, 5, w) * 4;
        assert_eq!(&out[at..at + 4], &rows[(5 * w + 3) * 4..(5 * w + 3) * 4 + 4]);
        assert_eq!(&out[out.len() - 4..], &[9u8; 4]);
        assert!(replaced(&uexp, 8, 8, &packed).is_none());
    }
}
