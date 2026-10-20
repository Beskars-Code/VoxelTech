//! How blocks take part in the game's voxel lighting: one entry per palette number, worked out by the mesher from the
//! baked shapes so the light and the drawn blocks agree.

use mesher::LightBlock;

use crate::VtTerrain;

/// How one palette number takes part in the voxel lighting (index = palette number). `kind` is 0 when sun and light
/// pass freely, 1 for a full opaque cube, 2 for a partial shape traced through `shape`. `filter` is the extra levels
/// sky and block light lose entering the cell. `emit_*` is the block light it gives (0 to 15 per channel).
/// `stops_sky_column` is 1 when sky light falling straight down stops being direct sky here. `shape` is 8 by 8 by 8
/// cells over the block, bit `x + 8 * (y + 8 * z)` (y up), set when at least half of the cell's voxels are solid for
/// opaque and see-through blocks (leaves), and an eighth for plants and torches (a thin stem still casts a thin shadow).
#[repr(C)]
pub struct VtLightBlock {
    kind: u8,
    filter: u8,
    emit_r: u8,
    emit_g: u8,
    emit_b: u8,
    stops_sky_column: u8,
    reserved: [u8; 2],
    shape: [u32; 16],
}

const _: () = assert!(size_of::<VtLightBlock>() == 72);

impl From<&LightBlock> for VtLightBlock {
    fn from(block: &LightBlock) -> Self {
        let [emit_r, emit_g, emit_b] = block.emit;
        Self {
            kind: block.kind as u8,
            filter: block.filter,
            emit_r,
            emit_g,
            emit_b,
            stops_sky_column: u8::from(block.stops_sky_column),
            reserved: [0; 2],
            shape: block.shape,
        }
    }
}

/// Writes the entries for palette numbers 0 to the lower of `capacity` and the palette size minus one into `out`, and
/// returns the palette size (the highest palette number + 1). Call with capacity 0 (`out` may be null) for the size.
///
/// # Safety
/// `terrain` must be live and `out` must have room for `capacity` entries.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_light_blocks(terrain: *const VtTerrain, out: *mut VtLightBlock, capacity: usize) -> usize {
    let blocks = unsafe { &*terrain }.mesher.light_blocks();
    for (number, block) in blocks.iter().take(capacity).enumerate() {
        unsafe { out.add(number).write(VtLightBlock::from(block)) };
    }
    blocks.len()
}
