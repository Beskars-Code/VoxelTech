//! Checking a look (one wearable per slot) and baking a creature's parts
//! wearing it.

use super::entity_type::{EntityType, Look};
use super::wearable::Wearable;
use crate::Content;
use crate::blocks::Glow;
use crate::model::{Palette, Step, VoxelModel, bake_layers};

/// Voxels store a color as one byte, so a look can use at most this many colors.
const MOST_COLORS: usize = 255;

pub(crate) fn check_look(entity: &EntityType, look: &Look, content: &Content) -> Result<(), String> {
    let mut colors = 0;
    for (slot, id) in look {
        if let Some(problem) = entity.unknown_slot(slot) {
            return Err(format!("look: {problem}"));
        }
        let wearable = content.wearable(id.as_str()).ok_or_else(|| format!("look: there is no wearable '{id}'"))?;
        if wearable.entity != entity.id || &wearable.slot != slot {
            return Err(format!(
                "look: '{id}' is made for slot '{}' of '{}', not slot '{slot}' of '{}'",
                wearable.slot, wearable.entity, entity.id
            ));
        }
        colors += wearable.palette.colors().len();
    }
    if colors > MOST_COLORS {
        return Err(format!("look: its wearables use {colors} colors together, at most {MOST_COLORS} fit"));
    }
    Ok(())
}

/// The default appearance fills only appearance slots, and the starting items
/// are worn items made for this entity, one per equipment slot.
pub(crate) fn check_entity_defaults(entity: &EntityType, content: &Content) -> Result<(), String> {
    let default = &entity.appearance.default;
    if let Some(slot) = default.keys().find(|slot| !entity.appearance.slots.contains(slot)) {
        return Err(format!("'appearance.default': '{slot}' is not one of the appearance slots: {}", entity.appearance.slots.join(", ")));
    }
    check_look(entity, default, content).map_err(|message| format!("'appearance.default': {message}"))?;
    let mut filled: Vec<&str> = Vec::new();
    for item in &entity.equipment.starting {
        content.item(item.as_str()).ok_or_else(|| format!("'equipment.starting': there is no item '{item}'"))?;
        let wearable = content
            .worn_wearable(item.as_str())
            .ok_or_else(|| format!("'equipment.starting': '{item}' is not something you wear"))?;
        if wearable.entity != entity.id {
            return Err(format!("'equipment.starting': '{item}' is made for '{}'", wearable.entity));
        }
        if filled.contains(&wearable.slot.as_str()) {
            return Err(format!("'equipment.starting': two items go in the '{}' slot", wearable.slot));
        }
        filled.push(&wearable.slot);
    }
    check_look(entity, &content.starting_look(entity), content).map_err(|message| format!("starting look: {message}"))
}

/// A creature's parts painted with a look, in part order, and the colors among them that glow.
pub struct Painted {
    pub parts: Vec<VoxelModel>,
    pub glow: Vec<Glow>,
}

/// Every part of the creature numbered `seed` (its varying colors as written
/// for `None`), with the look's wearables painted in slot order. Each paint box
/// is painted whole, then a bent part's pieces take their rows of it. The look
/// must have passed `check_look`.
pub(crate) fn paint_look(entity: &EntityType, look: &Look, content: &Content, seed: Option<u32>) -> Painted {
    let worn: Vec<&Wearable> = worn(entity, look, content).collect();
    let palettes: Vec<Palette> = worn.iter().map(|wearable| wearable.palette_for(seed)).collect();
    let painted: Vec<VoxelModel> = entity
        .paint_boxes
        .iter()
        .map(|paint| {
            let layers: Vec<_> = worn
                .iter()
                .zip(&palettes)
                .map(|(wearable, palette)| (palette, wearable.parts.get(&paint.name).map_or(&[] as &[Step], Vec::as_slice)))
                .collect();
            bake_layers(paint.size, &layers)
        })
        .collect();
    Painted {
        parts: entity.parts.iter().map(|part| painted[part.paint].rows(part.paint_row, part.size[1]).without(|voxel| part.pointed(voxel))).collect(),
        glow: worn.iter().zip(&palettes).flat_map(|(wearable, palette)| wearable.glow_in(palette)).collect(),
    }
}

/// The look's wearables, in slot order.
pub(crate) fn worn<'a>(entity: &'a EntityType, look: &'a Look, content: &'a Content) -> impl Iterator<Item = &'a Wearable> {
    entity.slots().filter_map(|slot| look.get(slot)).map(|id| content.wearable(id.as_str()).expect("look checked"))
}
