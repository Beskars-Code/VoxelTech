//! The way a placed block faces, as sections store it and the game asks for it:
//! content's `Facing` (up unless it hangs on a wall) in the database's types.

use spacetimedb::SpacetimeType;

/// The six ways a block can face, in the order of content's `Facing`.
#[derive(SpacetimeType, Clone, Copy, Debug, PartialEq, Eq)]
pub enum Facing {
    Up,
    Down,
    North,
    East,
    South,
    West,
}

/// A block of a section that does not face up (a torch on a wall): its index in the section's
/// `blocks` and its facing.
#[derive(SpacetimeType, Clone, Copy, Debug, PartialEq, Eq)]
pub struct CellFacing {
    pub cell: u16,
    pub facing: Facing,
}

/// Every facing in content's `Facing::ALL` order, which this enum shares.
const ALL: [Facing; 6] = [Facing::Up, Facing::Down, Facing::North, Facing::East, Facing::South, Facing::West];

impl From<Facing> for content::Facing {
    fn from(facing: Facing) -> Self {
        content::Facing::ALL[facing as usize]
    }
}

impl From<content::Facing> for Facing {
    fn from(facing: content::Facing) -> Self {
        ALL[usize::from(facing.number())]
    }
}

/// The block `blocks` away from `at` along `facing` (negative: against it).
pub(super) fn along(at: [i64; 3], facing: content::Facing, blocks: i64) -> [i64; 3] {
    let step = facing.step();
    std::array::from_fn(|axis| at[axis] + step[axis] * blocks)
}
