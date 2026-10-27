use std::borrow::Borrow;
use std::fmt;

use crate::content_id::valid_namespaced;
use super::effects::BlockEffects;
use super::facing::Facing;
use super::footprint::Footprint;
use super::glow::Glow;
use super::hardness::Hardness;
use super::icon::IconAnimation;
use super::light::BlockLight;
use super::placement::Placement;
use super::rotation::BlockRotation;
use super::surface::Surfaces;
use super::uses::Opens;
use crate::fluids::{Fluid, FluidState};
use crate::harvest::{Harvest, ItemDrop};
use crate::model::{DetailsDefinition, ModelDefinition};

/// A namespaced block ID such as `voxeltech:log`. Both parts use only
/// lowercase letters, digits and underscores.
#[derive(Clone, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct BlockId(String);

impl BlockId {
    pub fn parse(text: &str) -> Result<Self, String> {
        if valid_namespaced(text) {
            return Ok(Self(text.to_string()));
        }
        Err(format!("'{text}' is not a valid block ID: use 'namespace:name' with lowercase letters, digits and underscores"))
    }

    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl Borrow<str> for BlockId {
    fn borrow(&self) -> &str {
        &self.0
    }
}

impl fmt::Display for BlockId {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}

/// The ID of one placeable variant: `voxeltech:log/birch`, or just the block
/// ID (`voxeltech:stone`) for a block without variants.
#[derive(Clone, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct VariantId(String);

impl VariantId {
    pub(crate) fn whole_block(block: &BlockId) -> Self {
        Self(block.0.clone())
    }

    pub(crate) fn of(block: &BlockId, variant: &str) -> Self {
        Self(format!("{block}/{variant}"))
    }

    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl fmt::Display for VariantId {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}

/// One kind of block, such as stone or log. Gameplay that asks for the block
/// accepts every variant. Air is not a block type: it is the empty space between blocks.
pub struct BlockType {
    pub id: BlockId,
    pub name: String,
    /// Whether the block hides the faces of blocks behind it. Leaves do not.
    pub opaque: bool,
    /// Whether its relief extends into touching variants of the same block.
    pub connects: bool,
    /// How a fluid (water, lava) flows and is drawn; `None` for every other block. A fluid is a liquid:
    /// drawn as a surface you move through, without collision.
    pub fluid: Option<Fluid>,
    /// Plants are drawn as their own voxel model instead of terrain faces, and never hide the blocks behind them.
    pub plant: bool,
    /// Whether creatures move through it: liquids and most plants.
    pub passable: bool,
    /// The cells it takes: one, or more for a big plant (a tall torch takes two stacked).
    pub footprint: Footprint,
    /// How long it takes to break by hand in survival.
    pub hardness: Hardness,
    /// Blocks whose textures mix with this one's where they meet on one surface.
    pub blends_with: Vec<BlockId>,
    /// Whether the top and bottom faces' texture turns a random quarter turn per block (by its
    /// position), so noisy ground never shows the same block twice. Side faces keep their way up.
    pub random_rotation: bool,
    /// How its axis follows the face clicked during placement.
    pub rotation: BlockRotation,
    /// Light the block gives off, such as a torch's.
    pub light: Option<BlockLight>,
    /// Effects it plays, such as a torch's flame or debris when it breaks.
    pub effects: BlockEffects,
    /// Where it may be placed, when it hangs on another block (a torch); `None` for every other block.
    pub(crate) placement: Option<Placement>,
    /// How its item's icon loops in the inventory (a torch's flame flickers); `None` for a still icon.
    pub icon_animation: Option<IconAnimation>,
    /// What the world actually places and saves. Never empty.
    pub variants: Vec<Variant>,
}

impl BlockType {
    /// Whether it is a fluid's block (water, lava), which bodies move through.
    pub fn liquid(&self) -> bool {
        self.fluid.is_some()
    }

    /// A fluid's variant for one state of a cell (`voxeltech:water/level_3` for flowing 3); `None` for other blocks.
    pub fn fluid_variant(&self, state: FluidState) -> Option<&Variant> {
        self.variants.iter().find(|variant| variant.fluid == Some(state))
    }

    /// The way it faces when put against a solid block's face pointing `face` (up for a top), or `None`
    /// when it may not go there. A full block follows its rotation rule without hanging on its support.
    pub fn facing_against(&self, face: Facing) -> Option<Facing> {
        match &self.placement {
            Some(placement) => placement.facing_against(face),
            None => Some(self.rotation.facing_against(face)),
        }
    }

    /// Whether it hangs on the block behind its facing (below it when it faces up), so it breaks when that block goes.
    pub fn hangs(&self) -> bool {
        self.placement.is_some()
    }

    /// Whether it may also stand on a block of its own kind (sugar cane on sugar cane).
    pub fn stacks(&self) -> bool {
        self.placement.as_ref().is_some_and(|placement| placement.stacks)
    }

    /// Whether it may stand on the block variant `below` (a flower on grass, not on stone): any block for a block
    /// without a `placement.stands_on`.
    pub fn may_stand_on(&self, below: &str) -> bool {
        self.placement.as_ref().is_none_or(|placement| placement.may_stand_on(below))
    }

    /// Whether it gives way to a block placed in its cell: any passable block that does not hang (water), and one
    /// that hangs only when it says so (grass, flowers; never a torch).
    pub fn gives_way(&self) -> bool {
        self.passable && self.placement.as_ref().is_none_or(|placement| placement.replaceable)
    }

    /// How far its light and effects move from where they are in a one-block model when it faces `facing`, in
    /// blocks (x east, y up, z south, before turning to the facing): its wall shift on a wall, its standing shift
    /// otherwise (up to a tall torch's flame), nothing without placing rules.
    pub fn shift(&self, facing: Facing) -> [f32; 3] {
        self.placement.as_ref().map_or([0.0; 3], |placement| placement.shift(facing))
    }
}

/// One placeable form of a block type, such as a birch log.
pub struct Variant {
    pub id: VariantId,
    pub name: String,
    pub model: ModelDefinition,
    /// Its model on a wall (a wall torch), drawn hanging on a south wall facing north; `None` when a
    /// wall shows its own model turned.
    pub wall: Option<ModelDefinition>,
    /// Raised details drawn on top of its full-cube model: the block's, then its own.
    pub details: Option<DetailsDefinition>,
    /// Colors that glow by themselves, without giving light: the block's, then its own.
    pub glow: Vec<Glow>,
    /// How its voxels take light: the block's surface with its own on top.
    pub surfaces: Surfaces,
    /// For a fluid's variant, the state of a cell holding it (a source, flowing 3); `None` for other blocks.
    pub fluid: Option<FluidState>,
    /// The tool it wants (`harvest::break_time`, `harvests`): its own, else its block's; `None` when any tool does.
    pub harvest: Option<Harvest>,
    /// What breaking it gives when harvested: its own, else its block's, else one of itself. Fluids drop nothing.
    pub drops: Vec<ItemDrop>,
    /// Seconds its item burns as fuel: its own, else its block's.
    pub(crate) fuel: Option<f32>,
    /// What right click on it opens: its own, else its block's.
    pub opens: Option<Opens>,
}
