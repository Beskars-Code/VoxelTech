//! A wearable: one piece of what a creature looks like (a skin, hair, a
//! shirt, armor) that fills one slot and paints some of its parts, from
//! `definitions/wearables/`. Worn items will name the wearable they show.

use std::collections::BTreeMap;

use serde::Deserialize;

use crate::Content;
use crate::content_id::ContentId;
use crate::model::{Palette, Step};

pub struct Wearable {
    pub id: ContentId,
    pub name: String,
    /// The creature it is made for.
    pub entity: ContentId,
    pub slot: String,
    pub(crate) palette: Palette,
    /// The steps that paint each part, keyed by part name.
    pub(crate) parts: BTreeMap<String, Vec<Step>>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct WearableFile {
    id: ContentId,
    name: String,
    entity: ContentId,
    slot: String,
    #[serde(default)]
    colors: BTreeMap<String, String>,
    parts: BTreeMap<String, Vec<Step>>,
}

pub(crate) fn parse_wearable(text: &str, content: &Content) -> Result<Wearable, String> {
    let file: WearableFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    if file.name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    let entity = content.entity(file.entity.as_str()).ok_or_else(|| format!("'entity': there is no entity '{}'", file.entity))?;
    if let Some(problem) = entity.unknown_slot(&file.slot) {
        return Err(format!("'slot': {problem}"));
    }
    if file.parts.is_empty() {
        return Err("'parts' must paint at least one part".to_string());
    }
    let palette = Palette::empty().with(&file.colors)?;
    for (name, steps) in &file.parts {
        let part = entity.parts.iter().find(|part| &part.name == name).ok_or_else(|| {
            let known: Vec<&str> = entity.parts.iter().map(|part| part.name.as_str()).collect();
            format!("'parts': '{}' has no part '{name}', its parts are: {}", entity.id, known.join(", "))
        })?;
        for (index, step) in steps.iter().enumerate() {
            step.check(&palette, part.size)
                .map_err(|message| format!("part '{name}', step {} ({}): {message}", index + 1, step.kind()))?;
        }
    }
    Ok(Wearable { id: file.id, name: file.name, entity: file.entity, slot: file.slot, palette, parts: file.parts })
}
