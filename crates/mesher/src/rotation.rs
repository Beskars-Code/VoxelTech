//! Baked axis rotations. The model's up axis becomes east or south.

use content::{BlockRotation, Facing};

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) enum AxisRotation {
    Upright,
    East,
    South,
}

impl AxisRotation {
    pub fn extra_for(rotation: BlockRotation) -> &'static [Self] {
        match rotation {
            BlockRotation::Fixed => &[],
            BlockRotation::Axis => &[Self::East, Self::South],
        }
    }

    pub fn from_facing(facing: Facing) -> Self {
        match facing {
            Facing::Up | Facing::Down => Self::Upright,
            Facing::East | Facing::West => Self::East,
            Facing::North | Facing::South => Self::South,
        }
    }

    pub fn unrotate(self, [x, y, z]: [i32; 3], last: i32) -> [i32; 3] {
        match self {
            Self::Upright => [x, y, z],
            Self::East => [last - y, x, z],
            Self::South => [x, z, last - y],
        }
    }
}
