use crate::Mesher;
use crate::block_shape::BlockShape;
use crate::direction::{DIRECTIONS, Direction};

pub const SECTION_BLOCKS: usize = content::SECTION_BLOCKS as usize;

/// Blocks per side of a section plus a one-block border from its six neighbors.
pub const PADDED_SIDE: usize = SECTION_BLOCKS + 2;

/// A section's palette numbers with the border, x fastest, then z, then y
/// (the order sections are stored in). Inside blocks run from 1 to 15.
pub(crate) struct Section<'a> {
    pub mesher: &'a Mesher,
    pub blocks: &'a [u16],
    pub facings: &'a [u8],
}

pub(crate) type BlockPosition = [i32; 3];

const PADDED: i32 = PADDED_SIDE as i32;

impl Section<'_> {
    pub fn blocks_inside(&self) -> impl Iterator<Item = BlockPosition> {
        let inside = 1..=SECTION_BLOCKS as i32;
        inside.clone().flat_map(move |y| {
            let inside = inside.clone();
            inside.clone().flat_map(move |z| inside.clone().map(move |x| [x, y, z]))
        })
    }

    /// The palette number at a position of the padded section; 0 (air) past its border.
    pub fn number(&self, [x, y, z]: BlockPosition) -> u16 {
        if [x, y, z].iter().any(|&coordinate| !(0..PADDED).contains(&coordinate)) {
            return 0;
        }
        self.blocks[(x + PADDED * (z + PADDED * y)) as usize]
    }

    pub fn shape(&self, block: BlockPosition) -> Option<&BlockShape> {
        let [x, y, z] = block;
        let facing = self.facings.get((x + PADDED * (z + PADDED * y)) as usize).copied().unwrap_or(0);
        self.mesher.oriented_shape(self.number(block), content::Facing::from_number(facing).unwrap_or(content::Facing::Up))
    }

    pub fn neighbor(&self, block: BlockPosition, direction: Direction) -> u16 {
        self.number(self.neighbor_position(block, direction))
    }

    pub fn neighbor_position(&self, block: BlockPosition, direction: Direction) -> BlockPosition {
        let step = direction.step();
        [block[0] + step[0], block[1] + step[1], block[2] + step[2]]
    }

    /// Touching variants of this connectable block, including the section's padded neighbors.
    pub fn connections(&self, block: BlockPosition, shape: &BlockShape) -> u8 {
        if shape.connection_depth == 0 {
            return 0;
        }
        DIRECTIONS.iter().enumerate().fold(0, |bits, (index, &direction)| {
            let connected = self.shape(self.neighbor_position(block, direction))
                .is_some_and(|other| other.connection_depth > 0 && shape.same_block(other));
            bits | (u8::from(connected) << index)
        })
    }


    /// Whether the `neighbor` block hides the face of a block that touches it.
    /// Only opaque blocks do: see-through blocks (leaves) show what is behind
    /// them, even more of their own kind, so a tree's crown shows its inside.
    pub fn hides(&self, neighbor: u16) -> bool {
        self.mesher.shape(neighbor).is_some_and(|shape| shape.opaque)
    }
}
