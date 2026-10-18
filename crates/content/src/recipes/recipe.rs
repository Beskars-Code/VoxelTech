//! A recipe, from `definitions/recipes/*.json`: some items in the crafting
//! grid, one item out, made at a station in some seconds.

use std::collections::BTreeMap;

use serde::Deserialize;

use super::shape::{RecipeShape, parse_shape};
use crate::Content;
use crate::content_id::ContentId;

/// The longest one craft can take, in seconds.
const LONGEST_CRAFT_SECONDS: f32 = 600.0;

/// Where a recipe is made. A workbench or a furnace is a new variant here.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Station {
    /// In the player's hands, from what they carry.
    Hand,
}

/// Some number of one item.
#[derive(Clone, Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ItemCount {
    /// The item's ID. A block's item has its variant's ID, such as `voxeltech:log/oak`. In a shapeless recipe's
    /// `ingredients`, `#` and an item tag's ID (`#c:planks`) takes any of its items.
    pub item: String,
    pub count: u32,
}

#[derive(Debug)]
pub struct Recipe {
    pub id: ContentId,
    pub station: Station,
    /// Where its items go in the crafting grid, and so what one craft uses.
    pub shape: RecipeShape,
    /// What one craft makes.
    pub result: ItemCount,
    /// How long one craft takes, from 0 to `LONGEST_CRAFT_SECONDS`.
    pub seconds: f32,
}

/// A recipe file as written: `pattern` with `key` (shaped) or `ingredients` (shapeless).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct RecipeFile {
    id: ContentId,
    station: Station,
    pattern: Option<Vec<String>>,
    key: Option<BTreeMap<char, String>>,
    ingredients: Option<Vec<ItemCount>>,
    result: ItemCount,
    seconds: f32,
}

pub(crate) fn parse_recipe(text: &str, content: &Content) -> Result<Recipe, String> {
    let file: RecipeFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    let shape = parse_shape(file.pattern, file.key, file.ingredients, content)?;
    check_count(&file.result, content).map_err(|message| format!("'result': {message}"))?;
    if !(0.0..=LONGEST_CRAFT_SECONDS).contains(&file.seconds) {
        return Err(format!("'seconds' must be from 0 to {LONGEST_CRAFT_SECONDS}, found {}", file.seconds));
    }
    Ok(Recipe { id: file.id, station: file.station, shape, result: file.result, seconds: file.seconds })
}

/// Refuses a recipe that the grid filled for another recipe could make instead: filling the grid for a recipe may give
/// each cell any of its items (a tag's cells may mix kinds), and the grid makes the first matching recipe in ID order,
/// so no earlier recipe may take any such filling. Then filling the grid for a recipe always makes that recipe.
pub(crate) fn check_hidden_recipes(content: &Content) -> Result<(), String> {
    for recipe in content.recipes() {
        let filled = recipe.shape.cells();
        let earlier = content.recipes().take_while(|other| other.id != recipe.id);
        if let Some(other) = earlier.into_iter().find(|other| other.shape.could_take(&filled)) {
            return Err(format!(
                "the grid filled for recipe '{}' can make '{}', which comes first in ID order: change one so their items differ",
                recipe.id, other.id
            ));
        }
    }
    Ok(())
}

fn check_count(entry: &ItemCount, content: &Content) -> Result<(), String> {
    let item = content.item(&entry.item).ok_or_else(|| format!("there is no item '{}'", entry.item))?;
    if !(1..=item.stack).contains(&entry.count) {
        return Err(format!(
            "'count' must be from 1 to {} (what one slot of '{}' holds), found {}",
            item.stack, entry.item, entry.count
        ));
    }
    Ok(())
}
