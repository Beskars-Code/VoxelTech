//! Reads and checks an entity file (`definitions/entities/*.json`).

use serde::Deserialize;

use super::entity_type::{Animation, Appearance, Body, EntityType, Equipment, Movement, Part, Walk};
use super::stat::{StatFile, parse_stats};
use crate::Content;
use crate::content_id::{ContentId, valid_id_part};
use crate::model::LARGEST_SIDE;

/// Every part stays within this many voxels of the feet, so a model never spans a huge empty box.
const FARTHEST_VOXEL: i64 = 1024;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct EntityFile {
    id: ContentId,
    name: String,
    #[serde(default)]
    player: bool,
    body: Body,
    movement: Movement,
    appearance: Appearance,
    equipment: Equipment,
    parts: Vec<PartFile>,
    #[serde(default)]
    stats: Vec<StatFile>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct PartFile {
    name: String,
    size: [usize; 3],
    at: [i32; 3],
    pivot: [f32; 3],
    #[serde(default)]
    animation: Option<Animation>,
}

/// The default appearance and starting items are checked later, once the
/// wearables and items they name are loaded; the icons stats name are loaded already.
pub(crate) fn parse_entity(text: &str, content: &Content) -> Result<EntityType, String> {
    let file: EntityFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    if file.name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    check_body(&file.body)?;
    match &file.movement {
        Movement::Walk(walk) => check_walk(walk)?,
    }
    let slots = file.appearance.slots.iter().chain(&file.equipment.slots);
    check_names("appearance.slots and equipment.slots", slots.map(String::as_str))?;
    check_names("parts", file.parts.iter().map(|part| part.name.as_str()))?;
    let mut parts = Vec::new();
    for part in file.parts {
        check_part(&part).map_err(|message| format!("part '{}': {message}", part.name))?;
        parts.push(Part { name: part.name, size: part.size, at: part.at, pivot: part.pivot, animation: part.animation });
    }
    let stats = parse_stats(file.stats, content)?;
    Ok(EntityType {
        id: file.id,
        name: file.name,
        player: file.player,
        body: file.body,
        movement: file.movement,
        appearance: file.appearance,
        equipment: file.equipment,
        parts,
        stats,
    })
}

fn check_body(body: &Body) -> Result<(), String> {
    if !(body.width > 0.0 && body.height > 0.0) {
        return Err(format!("'body' width and height must be above 0, found {} and {}", body.width, body.height));
    }
    if !(body.eye_height > 0.0 && body.eye_height <= body.height) {
        return Err(format!("'body.eye_height' must be above 0 and at most the height, found {}", body.eye_height));
    }
    Ok(())
}

fn check_walk(walk: &Walk) -> Result<(), String> {
    if walk.fly_speed.is_some_and(|speed| speed.is_nan() || speed <= 0.0) {
        return Err(format!("'movement.walk.fly_speed' must be above 0, found {:?}", walk.fly_speed));
    }
    if !(walk.speed > 0.0 && walk.jump_speed >= 0.0) {
        return Err(format!(
            "'movement.walk' needs a speed above 0 and a jump_speed of at least 0, found {} and {}",
            walk.speed, walk.jump_speed
        ));
    }
    Ok(())
}

/// At least one name, each unique, in lowercase letters, digits and underscores.
fn check_names<'a>(field: &str, names: impl Iterator<Item = &'a str>) -> Result<(), String> {
    let mut seen: Vec<&str> = Vec::new();
    for name in names {
        if !valid_id_part(name) {
            return Err(format!("'{field}': '{name}' must use only lowercase letters, digits and underscores"));
        }
        if seen.contains(&name) {
            return Err(format!("'{field}': '{name}' is listed twice"));
        }
        seen.push(name);
    }
    if seen.is_empty() {
        return Err(format!("'{field}' must list at least one"));
    }
    Ok(())
}

fn check_part(part: &PartFile) -> Result<(), String> {
    if part.size.iter().any(|&side| side == 0 || side > LARGEST_SIDE) {
        return Err(format!("'size' must be from 1 to {LARGEST_SIDE} on each axis, found {:?}", part.size));
    }
    let reach = (0..3).flat_map(|axis| [i64::from(part.at[axis]), i64::from(part.at[axis]) + part.size[axis] as i64]);
    if reach.map(i64::abs).any(|distance| distance > FARTHEST_VOXEL) {
        return Err(format!("'at' and 'at' plus 'size' must stay within {FARTHEST_VOXEL} voxels of the feet, found at {:?}", part.at));
    }
    if !part.pivot.iter().all(|coordinate| coordinate.is_finite()) {
        return Err(format!("'pivot' must be numbers, found {:?}", part.pivot));
    }
    match part.animation {
        Some(Animation::Swing(swing)) if !(0.0..=180.0).contains(&swing.angle) || !(0.0..=1.0).contains(&swing.phase) => Err(
            format!("'swing' needs an angle from 0 to 180 and a phase from 0 to 1, found {} and {}", swing.angle, swing.phase),
        ),
        _ => Ok(()),
    }
}
