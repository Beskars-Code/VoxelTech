//! The JSON shape of a block file. `assemble` turns these into checked block types.

use std::collections::BTreeMap;

use serde::Deserialize;

use super::effects::BlockEffectsFile;
use super::glow::GlowFile;
use super::hardness::Hardness;
use super::icon::IconFile;
use super::light::LightFile;
use super::placement::PlacementFile;
use super::rotation::BlockRotation;
use super::surface::SurfaceFile;
use super::uses::Opens;
use crate::harvest::{DropFile, Harvest};
use crate::model::{DetailsFile, Step};

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct BlockFile {
    pub id: String,
    pub name: String,
    /// False for see-through blocks such as leaves, so their neighbors still draw the faces behind them.
    #[serde(default = "opaque_by_default")]
    pub opaque: bool,
    /// See-through terrain blocks extend their relief into touching variants of the same block.
    #[serde(default)]
    pub connects: bool,
    /// True for plants such as grass and flowers: drawn as their voxel model, never hiding the blocks behind them.
    #[serde(default)]
    pub plant: bool,
    /// Plants only: whether you walk through it. Plants are passable unless they say otherwise (cactus).
    #[serde(default)]
    pub passable: Option<bool>,
    /// Seconds to break by hand in survival, or "unbreakable". Plants 0, other blocks 1 by default.
    #[serde(default)]
    pub hardness: Option<Hardness>,
    /// How many cells it takes along x, y and z, facing north (a tall torch is [1, 2, 1]); one by default.
    #[serde(default)]
    pub size: Option<[u32; 3]>,
    pub model: ModelFile,
    /// Raised details drawn on top of the full-cube model (bumps, moss, pebbles). A block with a
    /// base and none of its own takes the base's.
    #[serde(default)]
    pub details: Option<DetailsFile>,
    /// Solid blocks only: shared model colors that glow by themselves, without giving light.
    #[serde(default)]
    pub glow: Option<GlowFile>,
    /// How its voxels take light (roughness, specular, metallic), for all of them and by color.
    #[serde(default)]
    pub surface: Option<SurfaceFile>,
    /// Block IDs whose textures mix with this block's where the two meet on one surface.
    #[serde(default)]
    pub blends_with: Vec<String>,
    /// Solid blocks only: turn the top and bottom faces' texture a random quarter turn per block.
    #[serde(default)]
    pub random_rotation: bool,
    #[serde(default)]
    pub rotation: BlockRotation,
    /// Light the block gives off, such as a torch's.
    #[serde(default)]
    pub light: Option<LightFile>,
    /// Effects the block plays: `ambient` on and on while near, `break` once when it disappears.
    #[serde(default)]
    pub effects: BlockEffectsFile,
    /// Where it may be placed: the faces it hangs on (a torch), and its model on a wall.
    #[serde(default)]
    pub placement: Option<PlacementFile>,
    /// How its item's icon moves in the inventory, such as a torch's flickering flame.
    #[serde(default)]
    pub icon: Option<IconFile>,
    /// The tool it wants: without it, it breaks slower and (from level 1) drops nothing. Any tool when absent.
    #[serde(default)]
    pub harvest: Option<Harvest>,
    /// What breaking it gives when harvested; one of itself when absent, nothing for `[]`.
    #[serde(default)]
    pub drops: Option<Vec<DropFile>>,
    /// Seconds its item burns in a furnace.
    #[serde(default)]
    pub fuel: Option<f32>,
    /// What right click on it opens: a workbench, storage or a machine.
    #[serde(default)]
    pub opens: Option<Opens>,
    #[serde(default)]
    pub variants: BTreeMap<String, VariantFile>,
}

/// The model every variant shares. `base` starts it from another block's model.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct ModelFile {
    #[serde(default)]
    pub base: Option<String>,
    #[serde(default)]
    pub colors: BTreeMap<String, String>,
    #[serde(default)]
    pub steps: Vec<Step>,
}

/// A variant's own layer, run after the shared model. The whole block of a
/// file without variants takes an empty one.
#[derive(Default, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct VariantFile {
    pub name: String,
    #[serde(default)]
    pub colors: BTreeMap<String, String>,
    #[serde(default)]
    pub steps: Vec<Step>,
    /// Its own details on top of the block's: colors added, steps run after.
    #[serde(default)]
    pub details: Option<DetailsFile>,
    /// Its own glowing colors, besides the block's.
    #[serde(default)]
    pub glow: Option<GlowFile>,
    /// How its voxels take light, on top of the block's.
    #[serde(default)]
    pub surface: Option<SurfaceFile>,
    /// Its own `harvest`, `drops`, `fuel` and `opens`, each replacing the block's.
    #[serde(default)]
    pub harvest: Option<Harvest>,
    #[serde(default)]
    pub drops: Option<Vec<DropFile>>,
    #[serde(default)]
    pub fuel: Option<f32>,
    #[serde(default)]
    pub opens: Option<Opens>,
}

fn opaque_by_default() -> bool {
    true
}

pub(crate) fn read_block_file(text: &str) -> Result<BlockFile, String> {
    serde_json::from_str(text).map_err(|err| err.to_string())
}
