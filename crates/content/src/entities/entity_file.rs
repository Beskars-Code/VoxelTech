//! Reads and checks an entity file (`definitions/entities/*.json`).

use serde::Deserialize;

use super::entity_type::{Appearance, Body, EntityType, Equipment, Fill, Movement, PaintBox, Part, Walk};
use super::life::{LifeFile, parse_life};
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
    animation: Option<ContentId>,
    /// Blocks walked per stride, for this creature's legs; the animation's own when left out.
    #[serde(default)]
    stride: Option<f32>,
    #[serde(default)]
    stats: Vec<StatFile>,
    #[serde(default)]
    life: Option<LifeFile>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct PartFile {
    name: String,
    size: [usize; 3],
    at: [i32; 3],
    pivot: [f32; 3],
    #[serde(default)]
    parent: Option<String>,
    #[serde(default)]
    bend: Option<Bend>,
}

/// A joint inside a part: the rows below `below` become their own part, which
/// rides on the rest and turns at the cut (a forearm on an arm, a shin on a leg).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Bend {
    name: String,
    below: usize,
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
    let (parts, paint_boxes) = parse_parts(file.parts)?;
    let part_names: Vec<&str> = parts.iter().map(|part| part.name.as_str()).collect();
    let animation = match &file.animation {
        Some(id) => {
            let definition = content.animation(id.as_str()).ok_or_else(|| format!("'animation': there is no animation '{id}'"))?;
            let mut animation = definition.for_parts(&part_names)?;
            if let Some(stride) = file.stride {
                if !(stride.is_finite() && stride > 0.0) {
                    return Err(format!("'stride' must be above 0 blocks, found {stride}"));
                }
                animation.stride = stride;
            }
            Some(animation)
        }
        None if file.stride.is_some() => return Err("'stride' needs an 'animation'".to_string()),
        None => None,
    };
    let stats = parse_stats(file.stats, content)?;
    let Movement::Walk(walk) = &file.movement;
    let life = file.life.map(|life| parse_life(life, walk, content)).transpose()?;
    Ok(EntityType {
        id: file.id,
        name: file.name,
        player: file.player,
        body: file.body,
        movement: file.movement,
        appearance: file.appearance,
        equipment: file.equipment,
        parts,
        paint_boxes,
        animation,
        stats,
        life,
    })
}

/// The parts in file order, each bent one followed by the piece below its bend and its joint fillers, and the boxes wearables paint.
fn parse_parts(files: Vec<PartFile>) -> Result<(Vec<Part>, Vec<PaintBox>), String> {
    let mut parts: Vec<Part> = Vec::new();
    let mut paint_boxes = Vec::new();
    for file in files {
        check_part(&file).map_err(|message| format!("part '{}': {message}", file.name))?;
        let parent = match &file.parent {
            Some(name) => Some(parts.iter().position(|part| &part.name == name).ok_or_else(|| {
                format!("part '{}': 'parent' must name a part listed above it, found '{name}'", file.name)
            })?),
            None => None,
        };
        let paint = paint_boxes.len();
        paint_boxes.push(PaintBox { name: file.name.clone(), size: file.size });
        let whole = Part { name: file.name, size: file.size, at: file.at, pivot: file.pivot, parent, fill: None, paint, paint_row: 0 };
        match file.bend {
            Some(bend) => {
                let upper = parts.len();
                let (top, bottom) = bend_part(whole, bend, upper)?;
                let fillers = joint_fillers(&bottom, top.paint_row, upper);
                parts.extend([top, bottom]);
                parts.extend(fillers);
            }
            None => parts.push(whole),
        }
    }
    check_names("parts", parts.iter().map(|part| part.name.as_str()))?;
    Ok((parts, paint_boxes))
}

/// Cuts a part at its bend: the rows above keep its name and joint, the rows
/// below become a part riding on it (the part at index `upper`), turning at the cut.
fn bend_part(whole: Part, bend: Bend, upper: usize) -> Result<(Part, Part), String> {
    let height = whole.size[1];
    if !(1..height).contains(&bend.below) {
        return Err(format!("part '{}': 'bend.below' must be from 1 to {}, found {}", whole.name, height - 1, bend.below));
    }
    let cut = whole.at[1] + bend.below as i32;
    let [x, _, z] = whole.size;
    let lower = Part {
        name: bend.name,
        size: [x, bend.below, z],
        at: whole.at,
        pivot: [whole.pivot[0], cut as f32, whole.pivot[2]],
        parent: Some(upper),
        fill: None,
        paint: whole.paint,
        paint_row: 0,
    };
    let top = Part { size: [x, height - bend.below, z], at: [whole.at[0], cut, whole.at[2]], paint_row: bend.below, ..whole };
    Ok((top, lower))
}

/// How many fillers each bend adds, turning evenly between its two pieces.
const FILLERS: usize = 4;

/// A bend's joint fillers (`<piece>_joint_1`, ...): each a copy of the row on
/// either side of the cut (`cut_row` of the paint box), riding on the upper
/// piece (index `upper`, the lower one follows it) and turning at the cut.
fn joint_fillers(lower: &Part, cut_row: usize, upper: usize) -> Vec<Part> {
    (1..=FILLERS)
        .map(|index| Part {
            name: format!("{}_joint_{index}", lower.name),
            size: [lower.size[0], 2, lower.size[2]],
            at: [lower.at[0], lower.at[1] + cut_row as i32 - 1, lower.at[2]],
            pivot: lower.pivot,
            parent: Some(upper),
            fill: Some(Fill { piece: upper + 1, share: index as f32 / (FILLERS + 1) as f32 }),
            paint: lower.paint,
            paint_row: cut_row - 1,
        })
        .collect()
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
    for (name, speed) in [("fly_speed", walk.fly_speed), ("run_speed", walk.run_speed)] {
        if speed.is_some_and(|speed| speed.is_nan() || speed <= 0.0) {
            return Err(format!("'movement.walk.{name}' must be above 0, found {speed:?}"));
        }
    }
    if let Some(hops) = walk.hops
        && !(hops.length.is_finite() && hops.length > 0.0 && hops.rest.is_finite() && hops.rest >= 0.0 && walk.jump_speed > 0.0)
    {
        return Err("'movement.walk.hops' needs a length above 0, a rest of at least 0 and a jump_speed above 0".to_string());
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
    Ok(())
}
