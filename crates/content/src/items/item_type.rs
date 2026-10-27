//! An item type, from `definitions/items/*.json`: anything that sits in a
//! container slot (a backpack, an equipment slot, later a machine).

use serde::Deserialize;

use super::stacking::{StackFile, Stacking};
use crate::Content;
use crate::blocks::{BlockId, Variant, VariantId, check_fuel};
use crate::content_error::ContentError;
use crate::content_id::ContentId;
use crate::effects::ShapeFile;
use crate::harvest::Tool;
use crate::model::ModelDefinition;

pub struct ItemType {
    /// The item's ID. A block's item has its variant's ID, such as `voxeltech:log/oak`.
    pub id: String,
    pub name: String,
    /// How many share a slot (`slot_limit`).
    pub stacking: Stacking,
    /// The wearable it shows when worn. A worn item sits in its wearable's
    /// slot; it always stacks to 1.
    pub wear: Option<ContentId>,
    /// The block variant it places, for a block's item.
    pub places: Option<VariantId>,
    /// Its own voxel model, drawn as its icon (a stick), for an item that is neither a block nor worn.
    pub model: Option<ModelDefinition>,
    /// The creature it puts on the ground where it is used (a spawn egg), in creative mode.
    pub spawns: Option<ContentId>,
    /// The fluid it holds (a water bucket), which it pours where it is used, becoming its empty container.
    pub fluid: Option<HeldFluid>,
    /// What it does as a tool, for a material's tool form (a copper pickaxe). A tool stacks to 1.
    pub tool: Option<Tool>,
    /// Seconds it burns as fuel (coal), when it burns.
    pub fuel: Option<f32>,
}

/// The fluid a full container holds, and the item it becomes once poured (a water bucket becomes a bucket).
pub struct HeldFluid {
    pub fluid: BlockId,
    pub empty: String,
}

/// The item every placeable block variant gets, without a file of its own.
pub(crate) fn block_item(variant: &Variant) -> ItemType {
    ItemType {
        id: variant.id.as_str().to_string(),
        name: variant.name.clone(),
        stacking: Stacking::Full,
        wear: None,
        places: Some(variant.id.clone()),
        model: None,
        spawns: None,
        fluid: None,
        tool: None,
        fuel: variant.fuel,
    }
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ItemFile {
    id: ContentId,
    name: String,
    /// A number from 1 to `LARGEST_STACK`, or `"full"`; 1 by default.
    #[serde(default)]
    stack: StackFile,
    #[serde(default)]
    wear: Option<ContentId>,
    /// Its icon as a small voxel model, written like an effect's shape (`size`, `colors`, `steps`).
    #[serde(default)]
    model: Option<ShapeFile>,
    #[serde(default)]
    spawns: Option<ContentId>,
    #[serde(default)]
    fluid: Option<HeldFluidFile>,
    /// Seconds it burns as fuel.
    #[serde(default)]
    fuel: Option<f32>,
}

/// `fluid`: the fluid a full container holds (`id`) and the item it becomes once poured (`empty`).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct HeldFluidFile {
    id: String,
    empty: ContentId,
}

pub(crate) fn parse_item(text: &str, content: &Content) -> Result<ItemType, String> {
    let file: ItemFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    let model = check_own_fields(&file)?;
    let stacking = file.stack.check()?;
    let fluid = check_kind(&file, stacking, content)?;
    let ItemFile { id, name, wear, spawns, fuel, .. } = file;
    Ok(ItemType { id: id.to_string(), name, stacking, wear, places: None, model, spawns, fluid, tool: None, fuel })
}

/// The fields every item may have: its name, its icon's model and how long it burns.
fn check_own_fields(file: &ItemFile) -> Result<Option<ModelDefinition>, String> {
    if file.name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    file.fuel.map(check_fuel).transpose()?;
    file.model.as_ref().map(|model| model.check().map_err(|message| format!("'model': {message}"))).transpose()
}

/// What kind of item it is beyond a plain one, each checked: worn, a spawn egg, or a full container (its fluid).
fn check_kind(file: &ItemFile, stacking: Stacking, content: &Content) -> Result<Option<HeldFluid>, String> {
    check_worn(file, stacking, content)?;
    check_spawns(file, content)?;
    file.fluid.as_ref().map(|held| check_held_fluid(held, file, stacking, content)).transpose()
}

/// An item you wear is drawn from its wearable.
fn check_worn(file: &ItemFile, stacking: Stacking, content: &Content) -> Result<(), String> {
    let Some(wear) = &file.wear else { return Ok(()) };
    check_wear(wear, stacking, content)?;
    if file.model.is_some() {
        return Err("an item you wear is drawn from its wearable: leave out 'model'".to_string());
    }
    Ok(())
}

/// A spawn egg puts a creature that is not the player on the ground, and is not worn.
fn check_spawns(file: &ItemFile, content: &Content) -> Result<(), String> {
    let Some(spawns) = &file.spawns else { return Ok(()) };
    let entity = content.entity(spawns.as_str()).ok_or_else(|| format!("'spawns': there is no creature '{spawns}'"))?;
    if entity.player {
        return Err("'spawns': players join, they are not spawned".to_string());
    }
    if file.wear.is_some() {
        return Err("an item is either worn or spawns a creature, not both".to_string());
    }
    Ok(())
}

/// A full container holds a fluid and stacks to 1, so pouring it leaves exactly one empty container.
fn check_held_fluid(held: &HeldFluidFile, file: &ItemFile, stacking: Stacking, content: &Content) -> Result<HeldFluid, String> {
    let fluid = content.block(&held.id).filter(|block| block.liquid()).ok_or_else(|| format!("'fluid.id': there is no fluid '{}'", held.id))?;
    if stacking != Stacking::Single {
        return Err("an item holding a fluid stacks to 1: leave out 'stack'".to_string());
    }
    if file.wear.is_some() || file.spawns.is_some() {
        return Err("an item holding a fluid is neither worn nor spawns a creature".to_string());
    }
    if held.empty == file.id {
        return Err("'fluid.empty' names the empty container, another item".to_string());
    }
    Ok(HeldFluid { fluid: fluid.id.clone(), empty: held.empty.to_string() })
}

/// Every full container's empty one is an item holding no fluid, checked once every item is loaded.
pub(crate) fn check_fluid_containers(content: &Content) -> Result<(), ContentError> {
    for item in content.items() {
        let Some(held) = &item.fluid else { continue };
        if !content.item(&held.empty).is_some_and(|empty| empty.fluid.is_none()) {
            let message = format!("'fluid.empty': '{}' is not an item holding no fluid", held.empty);
            return Err(ContentError::new(format!("items ({})", item.id), message));
        }
    }
    Ok(())
}

fn check_wear(wear: &ContentId, stacking: Stacking, content: &Content) -> Result<(), String> {
    let wearable = content.wearable(wear.as_str()).ok_or_else(|| format!("'wear': there is no wearable '{wear}'"))?;
    let entity = content.entity(wearable.entity.as_str()).expect("checked when the wearable loaded");
    if !entity.equipment.slots.contains(&wearable.slot) {
        return Err(format!(
            "'wear': '{wear}' paints the '{}' slot, which is part of how '{}' looks, not something it wears; its equipment slots are: {}",
            wearable.slot,
            entity.id,
            entity.equipment.slots.join(", ")
        ));
    }
    if stacking != Stacking::Single {
        return Err("an item you wear stacks to 1: leave out 'stack'".to_string());
    }
    Ok(())
}
