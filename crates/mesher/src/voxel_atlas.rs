//! The voxel atlas: every block's full 31-cube of colors as 31 height slices
//! of 32 by 32 texels (the voxels plus one unused padding texel), so the detail
//! material can read the exact color of any voxel a face shows, however deep.
//! Alpha is 255 for a solid voxel and 0 for an empty one. Empty voxels still
//! hold the color of the nearest solid voxel below them (else above): a ray
//! that stops at a covered side of its block shows that color.

use content::VOXELS_PER_SIDE;

use crate::atlas::TILE_TEXELS;
use crate::block_shape::{BlockShape, Packed};
use crate::direction::DIRECTIONS;

const SIDE: usize = VOXELS_PER_SIDE;
/// Slices side by side in one row of the texture.
pub const SLICES_PER_ROW: usize = 64;

/// RGBA8 pixels, no mips: the detail is only drawn up close, one texel per voxel.
/// Shape `i` (in tile order) owns slices `31 * i` to `31 * i + 30`, one per
/// height `y`; inside a slice, column is `x` and row is `z`.
pub struct VoxelAtlas {
    pub slices_per_row: u32,
    pub width: u32,
    pub height: u32,
    pub pixels: Vec<u8>,
}

impl VoxelAtlas {
    pub(crate) fn new(shapes: &[&BlockShape]) -> Self {
        let rows = (shapes.len() * SIDE).div_ceil(SLICES_PER_ROW).max(1).next_power_of_two();
        let (width, height) = (SLICES_PER_ROW * TILE_TEXELS, rows * TILE_TEXELS);
        let mut pixels = vec![0u8; width * height * 4];
        for (shape_index, shape) in shapes.iter().enumerate() {
            for y in 0..SIDE {
                let slice = shape_index * SIDE + y;
                let origin = ((slice % SLICES_PER_ROW) * TILE_TEXELS, (slice / SLICES_PER_ROW) * TILE_TEXELS);
                for z in 0..SIDE {
                    for x in 0..SIDE {
                        let color = filled_color(shape, [x, y, z]);
                        let solid = if shape.voxel([x, y, z]) != 0 { 255 } else { 0 };
                        let at = ((origin.1 + z) * width + origin.0 + x) * 4;
                        pixels[at..at + 4].copy_from_slice(&[(color >> 16) as u8, (color >> 8) as u8, color as u8, solid]);
                    }
                }
            }
        }
        Self { slices_per_row: SLICES_PER_ROW as u32, width: width as u32, height: height as u32, pixels }
    }
}

/// The voxel's color, or for an empty voxel the nearest solid one below it in
/// its column, else above it, else the block's color seen from above.
fn filled_color(shape: &BlockShape, [x, y, z]: [usize; 3]) -> Packed {
    let at = |height: usize| shape.voxel([x, height, z]);
    let below = (0..=y).rev().map(at).find(|&color| color != 0);
    let above = (y..SIDE).map(at).find(|&color| color != 0);
    below.or(above).unwrap_or_else(|| shape.face_color(DIRECTIONS[2]))
}
