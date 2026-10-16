//! Hashes of each variant's baked face tiles and details tiles, to prove a
//! change to the bakers leaves existing blocks as they were: print them before
//! and after the change, then compare the two outputs.

use content::Content;
use mesher::{DETAIL_ALPHA_PER_VOXEL, Mesher};

/// One line per variant: the hash of its face tiles (every mip, RGBA) and of
/// its details tiles (RGB and height, so only the height packed in alpha counts).
pub fn print_atlas_hashes(content: &Content) {
    for variant in content.variants() {
        let mesher = Mesher::new(content, [(1, variant.id.to_string())]);
        let tiles = hash(mesher.atlas().mips.iter().flatten().copied());
        let (texels, _) = mesher.details_atlas().pixels.as_chunks::<4>();
        let details = hash(texels.iter().flat_map(|&[r, g, b, a]| [r, g, b, a / DETAIL_ALPHA_PER_VOXEL]));
        println!("{} tiles {tiles:016x} details {details:016x}", variant.id);
    }
}

/// FNV-1a, which stays the same across Rust versions, so outputs compare over time.
fn hash(bytes: impl Iterator<Item = u8>) -> u64 {
    bytes.fold(0xcbf2_9ce4_8422_2325, |hash, byte| (hash ^ u64::from(byte)).wrapping_mul(0x0100_0000_01b3))
}
