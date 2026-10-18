//! The tile atlas: one 32 by 32 texture tile per block face, holding the
//! face's 31 by 31 voxel colors. Solid blocks fill their cube, so a tile is
//! their outermost voxel layer: alpha 255 minus how brightly the voxel glows
//! (0 for a lamp's glass). See-through blocks look a few voxels deep, with alpha 0 in a gap.
//! Appended coarse cutout profiles use coverage alpha and leave those original tiles unchanged.

use content::VOXELS_PER_SIDE;

use crate::block_shape::{BlockShape, Packed};
use crate::direction::DIRECTIONS;

/// Texels per tile side: the 31 voxels plus one padding texel that repeats the edge.
pub const TILE_TEXELS: usize = 32;
/// Relief deeper than this many voxels reads as the deepest height.
pub const RELIEF_VOXELS: usize = 15;
/// See-through blocks (leaves) show only voxels this close to a face; deeper
/// is a gap (alpha 0), cut out so the leaves behind show through.
const SEE_THROUGH_VOXELS: usize = 4;

const SIDE: usize = VOXELS_PER_SIDE;
const LAST: usize = SIDE - 1;
const TILES_PER_ROW: usize = 16;

/// RGBA8 pixels with a full mip chain down to one texel per tile, so tiles
/// never blend into each other.
pub struct TileAtlas {
    pub tiles_per_row: u32,
    pub tile_rows: u32,
    /// Mip 0 first. Each level halves both sides.
    pub mips: Vec<Vec<u8>>,
}

impl TileAtlas {
    pub(crate) fn new<'a>(shapes: impl Iterator<Item = &'a BlockShape>, coarse: &[crate::coarse::CoverageTile]) -> Self {
        let shapes: Vec<&BlockShape> = shapes.collect();
        let base_tiles = shapes.len() * DIRECTIONS.len();
        let tile_count = base_tiles + coarse.len();
        let tile_rows = tile_count.div_ceil(TILES_PER_ROW).max(1).next_power_of_two();
        let width = TILES_PER_ROW * TILE_TEXELS;
        let mut top = vec![0u8; width * tile_rows * TILE_TEXELS * 4];
        for (shape_index, shape) in shapes.iter().enumerate() {
            for direction in DIRECTIONS {
                let tile = shape_index * DIRECTIONS.len() + direction.index();
                let origin = ((tile % TILES_PER_ROW) * TILE_TEXELS, (tile / TILES_PER_ROW) * TILE_TEXELS);
                for (row, col, texel) in face_texels(shape, direction) {
                    let at = ((origin.1 + row) * width + origin.0 + col) * 4;
                    top[at..at + 4].copy_from_slice(&texel);
                }
            }
        }
        let tall = tile_rows * TILE_TEXELS;
        let mut mips = mip_chain(top, width, tall);
        for (index, tile) in coarse.iter().enumerate() {
            for (level, pixels) in tile.mips.iter().enumerate() {
                put_tile(&mut mips[level], width >> level, base_tiles + index, TILE_TEXELS >> level, pixels);
            }
        }
        Self { tiles_per_row: TILES_PER_ROW as u32, tile_rows: tile_rows as u32, mips }
    }
}

/// A texture and its halvings, down to one texel per tile.
fn mip_chain(top: Vec<u8>, width: usize, height: usize) -> Vec<Vec<u8>> {
    let mut mips = vec![top];
    while (width >> (mips.len() - 1)) > TILES_PER_ROW {
        let level = mips.len() - 1;
        mips.push(half(&mips[level], width >> level, height >> level));
    }
    mips
}

/// Every texel of one face's tile as `(row, column, rgba)`. Row is the face's `v`, column its `u`.
fn face_texels(shape: &BlockShape, direction: crate::direction::Direction) -> Vec<(usize, usize, [u8; 4])> {
    let mut texels = Vec::with_capacity(TILE_TEXELS * TILE_TEXELS);
    for row in 0..TILE_TEXELS {
        for col in 0..TILE_TEXELS {
            texels.push((row, col, face_texel(shape, direction, col.min(LAST), row.min(LAST))));
        }
    }
    texels
}

/// The texel showing voxel `(u, v)` of a face. A solid block shows its
/// outermost layer, with alpha 255 minus how brightly the voxel glows (0 for
/// a light's glow color: a lamp's glass). A see-through block looks a few
/// voxels deep: alpha is the height (255 on the face, lower in dents), and 0
/// for a gap.
pub(crate) fn face_texel(shape: &BlockShape, direction: crate::direction::Direction, u: usize, v: usize) -> [u8; 4] {
    let see_through = shape.is_see_through();
    let look = if see_through { SEE_THROUGH_VOXELS } else { 0 };
    let hit = (0..=look).find_map(|depth| {
        let color = shape.voxel(direction.cell(LAST - depth, u, v));
        (color != 0).then_some((depth, color))
    });
    if hit.is_none() && see_through {
        return [0; 4];
    }
    let (depth, color): (usize, Packed) = hit.unwrap_or((0, shape.face_color(direction)));
    let alpha = if see_through { 255 - (depth.min(RELIEF_VOXELS) * 240 / RELIEF_VOXELS) as u8 } else { 255 - shape.glow(color) };
    [(color >> 16) as u8, (color >> 8) as u8, color as u8, alpha]
}

fn put_tile(atlas: &mut [u8], width: usize, tile: usize, side: usize, pixels: &[u8]) {
    let origin = [(tile % TILES_PER_ROW) * side, (tile / TILES_PER_ROW) * side];
    for row in 0..side {
        let start = ((origin[1] + row) * width + origin[0]) * 4;
        atlas[start..start + side * 4].copy_from_slice(&pixels[row * side * 4..(row + 1) * side * 4]);
    }
}

/// The next mip level: each texel averages a 2 by 2 block of the level above.
fn half(pixels: &[u8], width: usize, height: usize) -> Vec<u8> {
    let (half_width, half_height) = (width / 2, height / 2);
    let mut out = vec![0u8; half_width * half_height * 4];
    for y in 0..half_height {
        for x in 0..half_width {
            for channel in 0..4 {
                let at = |dx: usize, dy: usize| u32::from(pixels[((2 * y + dy) * width + 2 * x + dx) * 4 + channel]);
                let sum = at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1);
                out[(y * half_width + x) * 4 + channel] = (sum / 4) as u8;
            }
        }
    }
    out
}
