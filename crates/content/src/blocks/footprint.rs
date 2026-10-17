//! The cells a block takes: one for most blocks, two stacked for a tall torch,
//! later two side by side for a bed or 3 by 7 by 3 for a flagpole. A block file's
//! `size` gives it in cells, drawn facing north; its model is that many blocks big.
//! The world stores the block in every cell it takes, each cell with its part:
//! part 0 is the cell it was placed in (its model's lowest corner), the others
//! count from there, x fastest, then z, then y.

use super::facing::Facing;
use crate::model::VOXELS_PER_SIDE;

/// The most cells a block takes along one side.
const LARGEST_SIDE: u32 = 8;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Footprint {
    /// Cells along x (east), y (up) and z (south) when it faces north.
    size: [u32; 3],
}

impl Footprint {
    pub const SINGLE: Footprint = Footprint { size: [1, 1, 1] };

    pub(crate) fn check(size: [u32; 3]) -> Result<Self, String> {
        if size.iter().any(|&side| !(1..=LARGEST_SIDE).contains(&side)) {
            return Err(format!("'size' gives 1 to {LARGEST_SIDE} cells along each side, found {size:?}"));
        }
        Ok(Self { size })
    }

    /// Whether it takes only one cell.
    pub fn is_single(&self) -> bool {
        *self == Self::SINGLE
    }

    /// How many cells tall it is when it is one cell wide and deep (a tall torch, tall grass), so it can grow as a stack.
    pub fn column_height(&self) -> Option<u32> {
        (self.size[0] == 1 && self.size[2] == 1).then_some(self.size[1])
    }

    /// How many cells it takes, which is how many parts it has.
    pub fn parts(&self) -> u16 {
        (self.size[0] * self.size[1] * self.size[2]) as u16
    }

    /// The size of its model in voxels.
    pub fn voxels(&self) -> [usize; 3] {
        self.size.map(|cells| cells as usize * VOXELS_PER_SIDE)
    }

    /// Where part `part` is from part 0 (x east, y up, z south) when the block faces `facing`, or `None` past its last part.
    pub fn offset(&self, part: u16, facing: Facing) -> Option<[i64; 3]> {
        if part >= self.parts() {
            return None;
        }
        let [width, _, depth] = self.size;
        let part = u32::from(part);
        let drawn = [part % width, part / (width * depth), part / width % depth].map(|cells| cells as f32);
        Some(facing.turn(drawn).map(|cells| cells.round() as i64))
    }

    /// Every part's offset from part 0 when the block faces `facing`, in part order.
    pub fn cells(&self, facing: Facing) -> impl Iterator<Item = (u16, [i64; 3])> + '_ {
        (0..self.parts()).filter_map(move |part| self.offset(part, facing).map(|offset| (part, offset)))
    }
}
