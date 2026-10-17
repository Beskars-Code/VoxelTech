//! Blocks taking several cells (a tall torch, later a bed or a flagpole) are
//! placed, found and removed whole. Each of their cells stores the block, its
//! facing and its part (content's `Footprint` numbers them); part 0, the cell it
//! was placed in, needs no entry, like every block taking one cell.

use content::{BlockType, Facing, Variant};
use spacetimedb::{ReducerContext, SpacetimeType};

use super::edit::block_of;
use super::section::{Cell, block_at, facing_at, part_at, set_block};

/// A cell of a section holding a part other than the first of a block taking several cells (a tall torch's upper
/// half): its index in the section's `blocks` and the part.
#[derive(SpacetimeType, Clone, Copy, Debug, PartialEq, Eq)]
pub struct CellPart {
    pub cell: u16,
    pub part: u16,
}

/// A placed block, whatever cell of it was asked about.
pub(super) struct Whole {
    /// Its part 0: the cell it was placed in.
    pub origin: [i64; 3],
    pub number: u16,
    pub facing: Facing,
    pub variant: &'static Variant,
    pub block: &'static BlockType,
    /// The part a cell holds that its block no longer has (its file's `size` shrank): that cell stands alone.
    lone_part: Option<u16>,
}

impl Whole {
    /// Every cell it takes, with its part.
    pub fn cells(&self) -> Vec<(u16, [i64; 3])> {
        match self.lone_part {
            Some(part) => vec![(part, self.origin)],
            None => cells_of(self.block, self.origin, self.facing),
        }
    }
}

/// The cells a block placed at `origin` facing `facing` takes, with their parts.
pub(super) fn cells_of(block: &BlockType, origin: [i64; 3], facing: Facing) -> Vec<(u16, [i64; 3])> {
    block.footprint.cells(facing).map(|(part, offset)| (part, std::array::from_fn(|axis| origin[axis] + offset[axis]))).collect()
}

/// The block one of whose cells is at `at`, or `None` for air (and a variant since removed).
pub(super) fn whole_at(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> Option<Whole> {
    let number = block_at(ctx, world_id, at);
    let (variant, block) = block_of(ctx, number)?;
    let facing = facing_at(ctx, world_id, at);
    let part = part_at(ctx, world_id, at);
    let Some(offset) = block.footprint.offset(part, facing) else {
        return Some(Whole { origin: at, number, facing, variant, block, lone_part: Some(part) });
    };
    let origin = std::array::from_fn(|axis| at[axis] - offset[axis]);
    Some(Whole { origin, number, facing, variant, block, lone_part: None })
}

/// Writes every cell of a block placed at `origin`. They must be inside the world.
pub(super) fn put_whole(ctx: &ReducerContext, world_id: u32, origin: [i64; 3], number: u16, block: &BlockType, facing: Facing) {
    for (part, at) in cells_of(block, origin, facing) {
        set_block(ctx, world_id, at, Cell { number, facing, part });
    }
}

/// Turns every cell of a block to air and gives where they were. A cell already holding something else is left alone.
pub(super) fn remove_whole(ctx: &ReducerContext, world_id: u32, whole: &Whole) -> Vec<[i64; 3]> {
    let mut removed = Vec::new();
    for (part, at) in whole.cells() {
        let still_ours = block_at(ctx, world_id, at) == whole.number && part_at(ctx, world_id, at) == part;
        if still_ours {
            set_block(ctx, world_id, at, Cell::AIR);
            removed.push(at);
        }
    }
    removed
}
