//! Canonical fluid surfaces use the detailed mesher's section-local corner rules.

use mesher::{FluidSurfaceCell, fluid_corner_heights, fluid_padded_edge};

use crate::blocks::{BlockKey, BlockTable};
use crate::cells::{Cells, LAYER, SIDE};

const SECTION: i64 = content::SECTION_BLOCKS as i64;
const HEIGHT_STEPS: f32 = 96.0;
const CORNER_BITS: usize = 7;

pub(crate) fn corner_bits(cells: &Cells, table: &BlockTable, index: usize) -> u32 {
    let Some(fluid) = table.get(cells.blocks[index]).fluid else { return 0; };
    let (world, local) = position(cells, index);
    let heights = fluid_corner_heights(local, |query| {
        let at = std::array::from_fn(|axis| world[axis] + i64::from(query[axis] - local[axis]));
        sample(cells, table, at, query, fluid.family)
    });
    heights.into_iter().flatten().enumerate().fold(0, |bits, (corner, height)| {
        bits | ((height * HEIGHT_STEPS).round() as u32) << (corner * CORNER_BITS)
    })
}

fn position(cells: &Cells, index: usize) -> ([i64; 3], [i32; 3]) {
    let (west, north) = cells.key.origin();
    let world = [west + (index % SIDE) as i64 - 1, (index / LAYER) as i64 - 1, north + (index / SIDE % SIDE) as i64 - 1];
    (world, world.map(|axis| (axis.rem_euclid(SECTION) + 1) as i32))
}

fn sample(cells: &Cells, table: &BlockTable, world: [i64; 3], local: [i32; 3], family: u16) -> FluidSurfaceCell {
    if fluid_padded_edge(local) { return FluidSurfaceCell::Air; }
    let (west, north) = cells.key.origin();
    let at = [world[0] - west + 1, world[1] + 1, world[2] - north + 1];
    let bounds = [SIDE as i64, cells.padded_rows() as i64, SIDE as i64];
    if at.iter().zip(bounds).any(|(&coordinate, end)| !(0..end).contains(&coordinate)) { return FluidSurfaceCell::Air; }
    let index = (at[0] + SIDE as i64 * at[2] + LAYER as i64 * at[1]) as usize;
    describe(cells.blocks[index], table, family)
}

fn describe(block: BlockKey, table: &BlockTable, family: u16) -> FluidSurfaceCell {
    if block as u16 == 0 { return FluidSurfaceCell::Air; }
    match table.get(block).fluid {
        Some(fluid) if fluid.family == family => FluidSurfaceCell::Same(fluid.state),
        _ => FluidSurfaceCell::Other,
    }
}
