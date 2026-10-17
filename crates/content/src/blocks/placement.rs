//! Where a block may be placed, from a block file's `placement`: the faces of
//! solid blocks it hangs on (a torch on a top or a side, never under one) and
//! how it looks on a wall. A block without one goes against any face of a solid
//! block, faces up and stays when its neighbors go.

use serde::Deserialize;

use super::facing::Facing;
use super::footprint::Footprint;
use crate::model::{Step, VOXELS_PER_SIDE};

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct PlacementFile {
    /// The faces of a solid block it may hang on: "top" (it stands on it) and "side" (on a wall).
    hangs_on: Vec<HangsOn>,
    /// How far its light and effects move from where a one-block model has them when it stands, in voxels
    /// (x east, y up, z south): up to a tall torch's flame.
    #[serde(default)]
    shift: [i32; 3],
    /// How it looks on a wall, when that is not its own model.
    #[serde(default)]
    pub wall: Option<WallFile>,
}

#[derive(Deserialize, Clone, Copy, PartialEq)]
#[serde(rename_all = "lowercase")]
enum HangsOn {
    Top,
    Side,
}

/// A block's model on a wall: drawn hanging on a south wall, facing north, and turned for the other walls.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct WallFile {
    /// How far its light and effects move from where its own model has them, in voxels (x east, y up, z south).
    #[serde(default)]
    shift: [i32; 3],
    /// Steps run instead of the model's, with its colors; a variant's own layer runs after them.
    pub steps: Vec<Step>,
}

/// A block's checked placing rules.
pub(crate) struct Placement {
    /// The ways it may face: up on a block's top, north to west on its sides.
    facings: Vec<Facing>,
    /// How far its light and effects move standing, in blocks, facing north.
    shift: [f32; 3],
    /// How far its light and effects move on a wall, in blocks, facing north.
    wall_shift: [f32; 3],
}

impl PlacementFile {
    pub(crate) fn check(&self, plant: bool, footprint: Footprint) -> Result<Placement, String> {
        if self.hangs_on.is_empty() {
            return Err("'placement.hangs_on' names \"top\", \"side\" or both".to_string());
        }
        let wall_shift = match &self.wall {
            Some(wall) => wall.check(plant, self.hangs_on.contains(&HangsOn::Side))?,
            None => [0.0; 3],
        };
        let shift = check_shift(self.shift, footprint.voxels()).map_err(|message| format!("'placement.shift' {message}"))?;
        Ok(Placement { facings: self.facings(), shift, wall_shift })
    }

    fn facings(&self) -> Vec<Facing> {
        let mut facings = Vec::new();
        for on in &self.hangs_on {
            match on {
                HangsOn::Top => facings.push(Facing::Up),
                HangsOn::Side => facings.extend(Facing::SIDES),
            }
        }
        facings
    }
}

impl WallFile {
    /// Its shift in blocks, once it is a plant's model for walls it may hang on, with steps and a shift inside the block.
    fn check(&self, plant: bool, hangs_on_sides: bool) -> Result<[f32; 3], String> {
        if !hangs_on_sides {
            return Err("'placement.wall' is for blocks that hang on a \"side\"".to_string());
        }
        if !plant {
            return Err("only plants have a 'placement.wall' model: other blocks are drawn as terrain faces".to_string());
        }
        if self.steps.is_empty() {
            return Err("'placement.wall.steps' needs at least one step".to_string());
        }
        check_shift(self.shift, [VOXELS_PER_SIDE; 3]).map_err(|message| format!("'placement.wall.shift' {message}"))
    }
}

/// A shift in blocks, once it stays within a model `size` voxels big.
fn check_shift(shift: [i32; 3], size: [usize; 3]) -> Result<[f32; 3], String> {
    if (0..3).any(|axis| shift[axis].unsigned_abs() as usize >= size[axis]) {
        let last = size.map(|side| side - 1);
        return Err(format!("stays within the model: up to {last:?} voxels either way, found {shift:?}"));
    }
    Ok(shift.map(|voxels| voxels as f32 / VOXELS_PER_SIDE as f32))
}

impl Placement {
    pub(crate) fn facing_against(&self, face: Facing) -> Option<Facing> {
        self.facings.contains(&face).then_some(face)
    }

    /// How far its light and effects move facing `facing`: on a wall, its wall shift.
    pub(crate) fn shift(&self, facing: Facing) -> [f32; 3] {
        if facing.is_side() { self.wall_shift } else { self.shift }
    }
}
