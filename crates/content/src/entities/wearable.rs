//! A wearable: one piece of what a creature looks like (a skin, hair, a
//! shirt, armor) that fills one slot and paints some of its parts, from
//! `definitions/wearables/`. Worn items will name the wearable they show.

use std::collections::BTreeMap;

use serde::Deserialize;

use crate::blocks::{Glow, GlowFile};
use crate::content_id::ContentId;
use crate::model::{Palette, Rgb, Step};
use crate::{Content, stable_hash};

pub struct Wearable {
    pub id: ContentId,
    pub name: String,
    /// The creature it is made for.
    pub entity: ContentId,
    pub slot: String,
    pub(crate) palette: Palette,
    /// The steps that paint each part, keyed by part name.
    pub(crate) parts: BTreeMap<String, Vec<Step>>,
    /// Colors that shine by themselves (a glowing frog's spots).
    glow: Option<GlowFile>,
    /// Colors whose hue differs from one creature to the next.
    vary: Option<Vary>,
}

/// Colors whose hue turns by a different amount on each creature, up to `hue`
/// degrees either way (180 reaches every hue), always the same for the same creature.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Vary {
    colors: Vec<String>,
    hue: f32,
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
    #[serde(default)]
    glow: Option<GlowFile>,
    #[serde(default)]
    vary: Option<Vary>,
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
    if let Some(glow) = &file.glow {
        glow.check(&palette)?;
    }
    if let Some(vary) = &file.vary {
        vary.check(&palette)?;
    }
    for (name, steps) in &file.parts {
        // A bent part is painted whole: its piece below the bend has no box of its own.
        let paint = entity.paint_boxes.iter().find(|paint| &paint.name == name).ok_or_else(|| {
            let known: Vec<&str> = entity.paint_boxes.iter().map(|paint| paint.name.as_str()).collect();
            format!("'parts': '{}' has no part '{name}' to paint, its parts are: {}", entity.id, known.join(", "))
        })?;
        for (index, step) in steps.iter().enumerate() {
            step.check(&palette, paint.size)
                .map_err(|message| format!("part '{name}', step {} ({}): {message}", index + 1, step.kind()))?;
        }
    }
    Ok(Wearable { id: file.id, name: file.name, entity: file.entity, slot: file.slot, palette, parts: file.parts, glow: file.glow, vary: file.vary })
}

impl Wearable {
    /// Its colors on the creature numbered `seed`, its `vary` colors turned by
    /// that creature's own amount; as written for `None`.
    pub(crate) fn palette_for(&self, seed: Option<u32>) -> Palette {
        match (&self.vary, seed) {
            (Some(vary), Some(seed)) => {
                let degrees = vary.turn(&self.id, seed);
                self.palette.recolored(&vary.colors, |color| turn_hue(color, degrees))
            }
            _ => self.palette.clone(),
        }
    }

    /// Its glowing colors, as `palette` (from `palette_for`) paints them.
    pub(crate) fn glow_in(&self, palette: &Palette) -> Vec<Glow> {
        self.glow.as_ref().map_or_else(Vec::new, |glow| glow.check(palette).expect("checked at load"))
    }

    /// Whether its colors differ from one creature to the next.
    pub fn varies(&self) -> bool {
        self.vary.is_some()
    }
}

impl Vary {
    fn check(&self, palette: &Palette) -> Result<(), String> {
        if self.colors.is_empty() {
            return Err("'vary': 'colors' must list at least one color".to_string());
        }
        if !(self.hue > 0.0 && self.hue <= 180.0) {
            return Err(format!("'vary': 'hue' must be above 0 and at most 180 degrees, found {}", self.hue));
        }
        match self.colors.iter().find(|name| palette.rgb(name).is_none()) {
            Some(name) => Err(format!("'vary': '{name}' is not one of the wearable's colors")),
            None => Ok(()),
        }
    }

    /// Degrees the creature numbered `seed` turns this wearable's colors.
    fn turn(&self, wearable: &ContentId, seed: u32) -> f32 {
        let hash = stable_hash(wearable.as_str().bytes().chain(seed.to_le_bytes()));
        let share = (hash >> 40) as f32 / (1u64 << 24) as f32;
        (2.0 * share - 1.0) * self.hue
    }
}

/// The same color with its hue turned by `degrees`, keeping its lightness and saturation.
fn turn_hue(color: Rgb, degrees: f32) -> Rgb {
    let [red, green, blue] = color.map(|channel| f32::from(channel) / 255.0);
    let (high, low) = (red.max(green).max(blue), red.min(green).min(blue));
    let chroma = high - low;
    if chroma == 0.0 {
        return color;
    }
    let sector = if high == red {
        ((green - blue) / chroma).rem_euclid(6.0)
    } else if high == green {
        (blue - red) / chroma + 2.0
    } else {
        (red - green) / chroma + 4.0
    };
    let sector = (sector + degrees / 60.0).rem_euclid(6.0);
    let middle = chroma * (1.0 - (sector % 2.0 - 1.0).abs());
    let turned = match sector as u32 {
        0 => [chroma, middle, 0.0],
        1 => [middle, chroma, 0.0],
        2 => [0.0, chroma, middle],
        3 => [0.0, middle, chroma],
        4 => [middle, 0.0, chroma],
        _ => [chroma, 0.0, middle],
    };
    let base = (high + low) / 2.0 - chroma / 2.0;
    turned.map(|channel| ((channel + base) * 255.0).round().clamp(0.0, 255.0) as u8)
}
