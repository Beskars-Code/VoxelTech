//! Hashes of each variant's baked face tiles and details tiles, to prove a
//! change to the bakers leaves existing blocks as they were: print them before
//! and after the change, then compare the two outputs.

use content::{Content, stable_hash};
use mesher::{DETAIL_ALPHA_PER_VOXEL, Mesher, TILE_TEXELS, TileAtlas};

/// One line per variant: the hash of its face tiles (every mip, RGBA) and of
/// its details tiles (RGB and height, so only the height packed in alpha counts).
pub fn print_atlas_hashes(content: &Content) -> Result<(), String> {
    for variant in content.variants() {
        let mesher = Mesher::new(content, [(1, variant.id.to_string())])?;
        let tiles = legacy_face_hash(mesher.atlas());
        let (texels, _) = mesher.details_atlas().pixels.as_chunks::<4>();
        let details = stable_hash(texels.iter().flat_map(|&[r, g, b, a]| [r, g, b, a / DETAIL_ALPHA_PER_VOXEL]));
        println!("{} tiles {tiles:016x} details {details:016x}", variant.id);
    }
    Ok(())
}

/// A single variant originally occupied six tiles in one zero-padded row. Read those actual tiles
/// at every mip after coarse profiles were appended, restoring only the original unused padding.
fn legacy_face_hash(atlas: &TileAtlas) -> u64 {
    stable_hash(atlas.mips.iter().enumerate().flat_map(|(level, pixels)| {
        let side = TILE_TEXELS >> level;
        let width = atlas.tiles_per_row as usize * side;
        (0..width * side * 4).map(move |byte| {
            if (byte / 4) % width < 6 * side { pixels[byte] } else { 0 }
        })
    }))
}
