//! The tile atlas: one 32 by 32 texture tile per block face, holding the
//! face's 31 by 31 voxel colors. Solid blocks fill their cube, so a tile is
//! their outermost voxel layer: alpha 255 minus how brightly the voxel glows
//! (0 for a lamp's glass). See-through blocks look a few voxels deep, with alpha 0 in a gap.
//! Appended coarse cutout profiles use coverage alpha and leave those original tiles unchanged.
//! A second atlas laid out the same says how each texel's voxel takes light (its block's `surface`).

use content::{Surface, VOXELS_PER_SIDE};

use crate::block_shape::{BlockShape, Packed};
use crate::direction::{DIRECTIONS, Direction};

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
    /// How each texel takes light, laid out like `mips`: roughness (varied per voxel), specular, metallic and facets
    /// (0 to 255).
    pub surfaces: Vec<Vec<u8>>,
    /// One linear RGBA texel per tile: fluid scroll, glow and pulse (default for other tiles).
    pub appearance: Vec<u8>,
}

impl TileAtlas {
    pub(crate) fn new<'a>(shapes: impl Iterator<Item = &'a BlockShape>, coarse: &[crate::coarse::CoverageTile]) -> Self {
        let shapes: Vec<&BlockShape> = shapes.collect();
        let base_tiles = shapes.len() * DIRECTIONS.len();
        let tile_count = base_tiles + coarse.len();
        let tile_rows = tile_count.div_ceil(TILES_PER_ROW).max(1).next_power_of_two();
        let width = TILES_PER_ROW * TILE_TEXELS;
        let mut top = vec![0u8; width * tile_rows * TILE_TEXELS * 4];
        let mut surface_top = vec![0u8; top.len()];
        let mut appearance = content::FluidAppearance::default().texel().repeat(TILES_PER_ROW * tile_rows);
        for (shape_index, shape) in shapes.iter().enumerate() {
            for direction in DIRECTIONS {
                let tile = shape_index * DIRECTIONS.len() + direction.index();
                if let Some(fluid) = shape.fluid {
                    appearance[tile * 4..tile * 4 + 4].copy_from_slice(&fluid.appearance.texel());
                }
                fill_face(shape, direction, tile, &mut top, &mut surface_top);
            }
        }
        let tall = tile_rows * TILE_TEXELS;
        let mut mips = mip_chain(top, width, tall);
        let mut surfaces = mip_chain(surface_top, width, tall);
        // Coarse profiles stand for plants far away, where the far terrain's own material lights them.
        let plain_surface = Surface::DEFAULT.bytes();
        for (index, tile) in coarse.iter().enumerate() {
            for (level, pixels) in tile.mips.iter().enumerate() {
                put_tile(&mut mips[level], width >> level, base_tiles + index, TILE_TEXELS >> level, pixels);
                let plain = plain_surface.repeat(pixels.len() / 4);
                put_tile(&mut surfaces[level], width >> level, base_tiles + index, TILE_TEXELS >> level, &plain);
            }
        }
        Self { tiles_per_row: TILES_PER_ROW as u32, tile_rows: tile_rows as u32, mips, surfaces, appearance }
    }
}

fn fill_face(shape: &BlockShape, direction: Direction, tile: usize, colors: &mut [u8], surfaces: &mut [u8]) {
    let width = TILES_PER_ROW * TILE_TEXELS;
    let origin = ((tile % TILES_PER_ROW) * TILE_TEXELS, (tile / TILES_PER_ROW) * TILE_TEXELS);
    for row in 0..TILE_TEXELS {
        for col in 0..TILE_TEXELS {
            let at = ((origin.1 + row) * width + origin.0 + col) * 4;
            let (u, v) = (col.min(LAST), row.min(LAST));
            colors[at..at + 4].copy_from_slice(&face_texel(shape, direction, u, v));
            surfaces[at..at + 4].copy_from_slice(&face_surface(shape, direction, u, v));
        }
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

/// The texel showing voxel `(u, v)` of a face. A solid block shows its
/// outermost layer, with alpha 255 minus how brightly the voxel glows (0 for
/// a light's glow color: a lamp's glass). A see-through block looks a few
/// voxels deep: alpha is the height (255 on the face, lower in dents), and 0
/// for a gap.
pub(crate) fn face_texel(shape: &BlockShape, direction: Direction, u: usize, v: usize) -> [u8; 4] {
    let see_through = shape.is_see_through();
    let Some((depth, color)) = face_voxel(shape, direction, u, v) else { return [0; 4] };
    let alpha = if see_through { 255 - (depth.min(RELIEF_VOXELS) * 240 / RELIEF_VOXELS) as u8 } else { 255 - shape.glow(color) };
    [(color >> 16) as u8, (color >> 8) as u8, color as u8, alpha]
}

/// How the voxel a face's texel `(u, v)` shows takes light: roughness (varied for that voxel), specular, metallic and
/// facets. The same voxel seen from two faces (on an edge) varies the same. A gap in a see-through block takes the
/// block's own surface (it is cut out anyway).
fn face_surface(shape: &BlockShape, direction: Direction, u: usize, v: usize) -> [u8; 4] {
    let Some((depth, color)) = face_voxel(shape, direction, u, v) else { return shape.surface(0).bytes() };
    let [x, y, z] = direction.cell(LAST - depth, u, v).map(|axis| axis as u32);
    shape.surface(color).varied(super::pick([x, y, z, color])).bytes()
}

/// The voxel a face's texel `(u, v)` shows and how deep it lies: the outermost layer of a solid block (its face's
/// average color where that is empty), a few voxels deep for a see-through block (`None` for a gap).
fn face_voxel(shape: &BlockShape, direction: Direction, u: usize, v: usize) -> Option<(usize, Packed)> {
    let see_through = shape.is_see_through();
    let look = if see_through { SEE_THROUGH_VOXELS } else { 0 };
    let hit = (0..=look).find_map(|depth| {
        let color = shape.voxel(direction.cell(LAST - depth, u, v));
        (color != 0).then_some((depth, color))
    });
    if see_through { hit } else { Some(hit.unwrap_or((0, shape.face_color(direction)))) }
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
