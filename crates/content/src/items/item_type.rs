//! An item type, from `definitions/items/*.json`: anything that sits in a
//! container slot (a backpack, an equipment slot, later a machine).

use serde::Deserialize;

use crate::Content;
use crate::blocks::{Variant, VariantId};
use crate::content_id::ContentId;
use crate::effects::ShapeFile;
use crate::model::ModelDefinition;

/// The most items one slot can hold.
pub const LARGEST_STACK: u32 = 999;

/// How many blocks of one kind fit in a slot.
pub const BLOCK_STACK: u32 = 64;

pub struct ItemType {
    /// The item's ID. A block's item has its variant's ID, such as `voxeltech:log/oak`.
    pub id: String,
    pub name: String,
    /// How many fit in one slot.
    pub stack: u32,
    /// The wearable it shows when worn. A worn item sits in its wearable's
    /// slot; it always stacks to 1.
    pub wear: Option<ContentId>,
    /// The block variant it places, for a block's item.
    pub places: Option<VariantId>,
    /// Its own voxel model, drawn as its icon (a stick), for an item that is neither a block nor worn.
    pub model: Option<ModelDefinition>,
    /// The creature it puts on the ground where it is used (a spawn egg), in creative mode.
    pub spawns: Option<ContentId>,
}

/// The item every placeable block variant gets, without a file of its own.
pub(crate) fn block_item(variant: &Variant) -> ItemType {
    ItemType {
        id: variant.id.as_str().to_string(),
        name: variant.name.clone(),
        stack: BLOCK_STACK,
        wear: None,
        places: Some(variant.id.clone()),
        model: None,
        spawns: None,
    }
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ItemFile {
    id: ContentId,
    name: String,
    #[serde(default = "one")]
    stack: u32,
    #[serde(default)]
    wear: Option<ContentId>,
    /// Its icon as a small voxel model, written like an effect's shape (`size`, `colors`, `steps`).
    #[serde(default)]
    model: Option<ShapeFile>,
    #[serde(default)]
    spawns: Option<ContentId>,
}

fn one() -> u32 {
    1
}

pub(crate) fn parse_item(text: &str, content: &Content) -> Result<ItemType, String> {
    let file: ItemFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    if file.name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    if !(1..=LARGEST_STACK).contains(&file.stack) {
        return Err(format!("'stack' must be from 1 to {LARGEST_STACK}, found {}", file.stack));
    }
    if let Some(wear) = &file.wear {
        check_wear(wear, file.stack, content)?;
    }
    if file.wear.is_some() && file.model.is_some() {
        return Err("an item you wear is drawn from its wearable: leave out 'model'".to_string());
    }
    if let Some(spawns) = &file.spawns {
        let entity = content.entity(spawns.as_str()).ok_or_else(|| format!("'spawns': there is no creature '{spawns}'"))?;
        if entity.player {
            return Err("'spawns': players join, they are not spawned".to_string());
        }
        if file.wear.is_some() {
            return Err("an item is either worn or spawns a creature, not both".to_string());
        }
    }
    let model = file.model.as_ref().map(|model| model.check().map_err(|message| format!("'model': {message}"))).transpose()?;
    Ok(ItemType { id: file.id.to_string(), name: file.name, stack: file.stack, wear: file.wear, places: None, model, spawns: file.spawns })
}

fn check_wear(wear: &ContentId, stack: u32, content: &Content) -> Result<(), String> {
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
    if stack != 1 {
        return Err(format!("an item you wear stacks to 1, found 'stack': {stack}"));
    }
    Ok(())
}
