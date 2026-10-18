//! Where a block may be placed, from a block file's `placement`: the faces of
//! solid blocks it hangs on (a torch on a top or a side, never under one) and
//! how it looks on a wall. A block without one goes against any face of a solid
//! block, faces up and stays when its neighbors go.

use serde::Deserialize;

use super::facing::Facing;
use super::footprint::Footprint;
use crate::Content;
use crate::model::{Step, VOXELS_PER_SIDE};
use crate::tags::BlockSet;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct PlacementFile {
    /// The faces of a solid block it may hang on: "top" (it stands on it) and "side" (on a wall).
    hangs_on: Vec<HangsOn>,
    /// How far its light and effects move from where a one-block model has them when it stands, in voxels
    /// (x east, y up, z south): up to a tall torch's flame.
    #[serde(default)]
    shift: [i32; 3],
    /// Whether it may also stand on a block of its own kind (sugar cane, bamboo), so a stack breaks from where it is cut.
    #[serde(default)]
    stacks: bool,
    /// Whether a block placed in its cell replaces it (grass, flowers); one that does not stays (a torch).
    #[serde(default)]
    replaceable: bool,
    /// The blocks it may stand on (`#voxeltech:fertile` for grass and flowers), by ID, variant ID or block tag;
    /// empty for any solid block.
    #[serde(default)]
    stands_on: BlockSet,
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
    /// Whether it may also stand on a block of its own kind.
    pub(crate) stacks: bool,
    /// Whether a block placed in its cell replaces it.
    pub(crate) replaceable: bool,
    /// The blocks it may stand on; empty for any solid block.
    pub(crate) stands_on: BlockSet,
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
        if self.stacks && self.hangs_on != [HangsOn::Top] {
            return Err("'placement.stacks' is for blocks that hang only on a \"top\"".to_string());
        }
        if !self.stands_on.is_empty() && !self.hangs_on.contains(&HangsOn::Top) {
            return Err("'placement.stands_on' is for blocks that hang on a \"top\"".to_string());
        }
        Ok(Placement {
            facings: self.facings(),
            shift,
            wall_shift,
            stacks: self.stacks,
            replaceable: self.replaceable,
            stands_on: self.stands_on.clone(),
        })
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
    /// Works out `stands_on`'s blocks and tags, once every block and tag is loaded.
    pub(crate) fn resolve(&mut self, content: &Content) -> Result<(), String> {
        self.stands_on.resolve(content).map_err(|message| format!("'placement.stands_on': {message}"))
    }

    /// Whether it may stand on the block variant `below`.
    pub(crate) fn may_stand_on(&self, below: &str) -> bool {
        self.stands_on.is_empty() || self.stands_on.contains(below)
    }

    pub(crate) fn facing_against(&self, face: Facing) -> Option<Facing> {
        self.facings.contains(&face).then_some(face)
    }

    /// How far its light and effects move facing `facing`: on a wall, its wall shift.
    pub(crate) fn shift(&self, facing: Facing) -> [f32; 3] {
        if facing.is_side() { self.wall_shift } else { self.shift }
    }
}
