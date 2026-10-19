//! The details atlas: for each block with raised details, one tile per face
//! holding the face's whole details pattern (`DETAIL_PATTERN_BLOCKS` blocks
//! wide), which the details material lays over the world by position. Each
//! texel is the detail's color (the face's own color under it when the
//! detail has none) and, in alpha, its height (`DETAIL_ALPHA_PER_VOXEL` per
//! voxel, 0 for none) plus how brightly that color glows (0 to
//! `DETAIL_GLOW_LEVELS`). Details are only drawn up close, read one texel at
//! a time, so the atlas has no mips. A second atlas laid out the same says how
//! each detail takes light (its color's surface).

use content::{DETAIL_PATTERN_BLOCKS, DETAIL_VOXELS, VOXELS_PER_SIDE};

use crate::block_shape::{BlockShape, pack};
use crate::direction::{DIRECTIONS, Direction};

const SIDE: usize = VOXELS_PER_SIDE;
const LAST: usize = SIDE - 1;
/// Texels across a pattern.
const PATTERN: usize = SIDE * DETAIL_PATTERN_BLOCKS;
/// Texels per tile side: the pattern plus one padding texel, like the face tiles.
pub const DETAIL_TILE_TEXELS: usize = PATTERN + 1;
/// Detail height to alpha, leaving each height room for the glow under the
/// next: 8 voxels make 224, and the brightest glow adds 27 (251).
pub const DETAIL_ALPHA_PER_VOXEL: u8 = 255 / (DETAIL_VOXELS + 1);
/// The brightest glow a detail texel's alpha holds on top of its height.
const DETAIL_GLOW_LEVELS: u8 = DETAIL_ALPHA_PER_VOXEL - 1;
const TILES_PER_ROW: usize = 16;

/// RGBA8 pixels, `tiles_per_row * DETAIL_TILE_TEXELS` wide and `tile_rows * DETAIL_TILE_TEXELS` tall.
pub struct DetailsAtlas {
    pub tiles_per_row: u32,
    pub tile_rows: u32,
    pub pixels: Vec<u8>,
    /// How each detail takes light, laid out like `pixels`: roughness (varied per texel), specular, metallic and
    /// facets (0 to 255; all 0 where there is no detail).
    pub surfaces: Vec<u8>,
}

impl DetailsAtlas {
    pub(crate) fn new(shapes: &[&BlockShape]) -> Self {
        let with_details: Vec<&BlockShape> = shapes.iter().copied().filter(|shape| shape.details.is_some()).collect();
        let tile_rows = (with_details.len() * DIRECTIONS.len()).div_ceil(TILES_PER_ROW).max(1);
        let width = TILES_PER_ROW * DETAIL_TILE_TEXELS;
        let mut pixels = vec![0u8; width * tile_rows * DETAIL_TILE_TEXELS * 4];
        let mut surfaces = vec![0u8; pixels.len()];
        for shape in with_details {
            for direction in DIRECTIONS {
                let Some(tile) = shape.detail_tile(direction).map(|tile| tile as usize) else { continue };
                let origin = ((tile % TILES_PER_ROW) * DETAIL_TILE_TEXELS, (tile / TILES_PER_ROW) * DETAIL_TILE_TEXELS);
                for row in 0..DETAIL_TILE_TEXELS {
                    for col in 0..DETAIL_TILE_TEXELS {
                        let at = ((origin.1 + row) * width + origin.0 + col) * 4;
                        let texel = texel(shape, direction, (row, col));
                        pixels[at..at + 4].copy_from_slice(&texel);
                        if texel[3] > 0 {
                            let color = pack([texel[0], texel[1], texel[2]]);
                            let pick = super::pick([direction.index() as u32, row as u32, col as u32, color]);
                            surfaces[at..at + 4].copy_from_slice(&shape.surface(color).varied(pick).bytes());
                        }
                    }
                }
            }
        }
        Self { tiles_per_row: TILES_PER_ROW as u32, tile_rows: tile_rows as u32, pixels, surfaces }
    }
}

/// One texel of a face's details tile. `(row, col)` count across the whole
/// pattern (the padding repeats its last texel), so they reach past the
/// outermost voxel layer's first block.
fn texel(shape: &BlockShape, direction: Direction, (row, col): (usize, usize)) -> [u8; 4] {
    let Some(details) = &shape.details else { return [0; 4] };
    let (row, col) = (row.min(PATTERN - 1), col.min(PATTERN - 1));
    let (height, [r, g, b]) = details.pattern.at(direction.axis, direction.positive, direction.cell(LAST, col, row));
    if height == 0 {
        return [0; 4];
    }
    let glow = (f32::from(shape.glow(pack([r, g, b]))) / 255.0 * f32::from(DETAIL_GLOW_LEVELS)).round() as u8;
    [r, g, b, height * DETAIL_ALPHA_PER_VOXEL + glow]
}
