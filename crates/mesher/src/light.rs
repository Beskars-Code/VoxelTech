//! How a palette entry takes part in voxel lighting, worked out from its baked shape: whether sky light, block
//! light and the sun's rays pass it, what it gives, and a coarse picture of its shape for tracing sun rays.

use std::ops::Range;

use content::VOXELS_PER_SIDE;

use crate::block_shape::BlockShape;

/// The coarse shape is this many cells along each axis of the block.
const CELLS: usize = 8;

/// The 32-bit words holding the coarse shape's bits.
const WORDS: usize = CELLS.pow(3) / 32;

/// The filter of an entry that lets no sky or block light in (an opaque block, lava).
const BLOCKED: u8 = 15;

/// How a palette entry's shape stops the sun's rays.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(u8)]
pub enum LightKind {
    /// Sun and light pass freely: air, numbers without a block, liquids.
    #[default]
    Clear = 0,
    /// A full opaque cube: stops sky light, block light and sun rays.
    Cube = 1,
    /// A partial shape (a plant, leaves, a torch): sun rays are traced through its `shape`.
    Partial = 2,
}

/// One palette entry in the lighting.
#[derive(Clone, Copy, Debug, Default)]
pub struct LightBlock {
    pub kind: LightKind,
    /// Extra levels sky and block light lose entering the cell: 0 for air and plants, 1 for leaves, 2 for water, 15
    /// for opaque blocks and liquids that glow (lava).
    pub filter: u8,
    /// Block light the entry gives in each color channel, 0 to 15.
    pub emit: [u8; 3],
    /// Whether sky light falling straight down stops being direct sky here: opaque blocks, leaves and liquids.
    pub stops_sky_column: bool,
    /// 8 by 8 by 8 cells over the block, bit `x + 8 * (y + 8 * z)` of 512 (`y` up), set when enough of the cell's
    /// voxels are solid (`Fill`). All set for a full cube, none for `Clear`.
    pub shape: [u32; WORDS],
}

/// How full a coarse cell must be to stop the sun's rays, as a share of its voxels.
#[derive(Clone, Copy)]
enum Fill {
    /// Half: leaves and other see-through blocks keep the gaps that make dappled light.
    Half,
    /// An eighth: a plant's thin stems, blades and a torch's stick still cast a thin shadow.
    Eighth,
}

impl Fill {
    fn holds(self, filled: usize, total: usize) -> bool {
        match self {
            Fill::Half => filled * 2 >= total,
            Fill::Eighth => filled > 0 && filled * 8 >= total,
        }
    }
}

impl LightBlock {
    pub(crate) fn of(shape: &BlockShape) -> Self {
        let fill = if shape.opaque || shape.is_see_through() { Fill::Half } else { Fill::Eighth };
        let (cells, solid) = coarse_shape(shape, fill);
        let light = shape.light.as_ref();
        let emit = light.map_or([0; 3], |light| light.color.map(|channel| ((u32::from(light.level) * u32::from(channel) + 127) / 255) as u8));
        let (kind, filter, stops_sky_column) = classify(shape, solid);
        let shape = if kind == LightKind::Clear { [0; WORDS] } else { cells };
        Self { kind, filter, emit, stops_sky_column, shape }
    }
}

/// A shape's kind, filter and whether it stops the sky's column, given how many of its voxels are solid.
fn classify(shape: &BlockShape, solid: usize) -> (LightKind, u8, bool) {
    if shape.liquid {
        (LightKind::Clear, if shape.light.is_some() { BLOCKED } else { 2 }, true)
    } else if solid == 0 {
        (LightKind::Clear, 0, false)
    } else if shape.opaque {
        (opaque_kind(solid), BLOCKED, true)
    } else if shape.is_see_through() {
        (LightKind::Partial, 1, true)
    } else {
        (LightKind::Partial, 0, false)
    }
}

/// An opaque shape is a full cube only when every voxel of the block is solid.
fn opaque_kind(solid: usize) -> LightKind {
    if solid == VOXELS_PER_SIDE.pow(3) { LightKind::Cube } else { LightKind::Partial }
}

/// The coarse shape of a block and how many of its voxels are solid.
fn coarse_shape(shape: &BlockShape, fill: Fill) -> ([u32; WORDS], usize) {
    let mut cells = [0; WORDS];
    let mut solid = 0;
    for bit in 0..CELLS.pow(3) {
        let [xs, ys, zs] = [bit % CELLS, bit / CELLS % CELLS, bit / (CELLS * CELLS)].map(voxels_of);
        let total = xs.len() * ys.len() * zs.len();
        let mut filled = 0;
        for z in zs {
            for y in ys.clone() {
                filled += xs.clone().filter(|&x| shape.voxel([x, y, z]) != 0).count();
            }
        }
        solid += filled;
        if fill.holds(filled, total) {
            cells[bit / 32] |= 1 << (bit % 32);
        }
    }
    (cells, solid)
}

/// The voxels along one axis a cell covers: 3 for the first of the 8 cells, 4 for the others.
fn voxels_of(cell: usize) -> Range<usize> {
    cell * VOXELS_PER_SIDE / CELLS..(cell + 1) * VOXELS_PER_SIDE / CELLS
}
