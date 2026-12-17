//! How a full block turns when placed against a face.

use serde::Deserialize;

use super::facing::Facing;

#[derive(Clone, Copy, Debug, Default, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "lowercase")]
pub enum BlockRotation {
    #[default]
    Fixed,
    Axis,
}

impl BlockRotation {
    pub fn facing_against(self, face: Facing) -> Facing {
        match self {
            Self::Fixed => Facing::Up,
            Self::Axis => match face {
                Facing::Up | Facing::Down => Facing::Up,
                Facing::East | Facing::West => Facing::East,
                Facing::North | Facing::South => Facing::South,
            },
        }
    }
}
