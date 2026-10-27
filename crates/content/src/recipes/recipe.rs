//! A recipe, from `definitions/recipes/*.json`: some items in the crafting
//! grid, one item out, made at a station in some seconds. A file with
//! `machine` is a machine's recipe instead (`machine_recipe.rs`).

use std::collections::BTreeMap;

use serde::Deserialize;

use super::machine_recipe::{MachineRecipe, parse_machine_recipe};
use super::shape::{RecipeShape, parse_shape};
use crate::Content;
use crate::content_id::ContentId;
use crate::items::{LARGEST_STACK, slot_limit};

/// The longest one craft can take, in seconds.
pub(super) const LONGEST_CRAFT_SECONDS: f32 = 600.0;

/// Where a grid recipe is made. A new place to craft is a new variant here.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Station {
    /// In the player's hands, from what they carry: in the inventory's grid, and at a workbench.
    Hand,
    /// Only in a workbench's grid.
    Workbench,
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

/// A recipe file: a grid recipe, or a machine's recipe when it names a `machine`.
pub(crate) enum RecipeOfFile {
    Grid(Recipe),
    Machine(MachineRecipe),
}

pub(crate) fn parse_recipe(text: &str, content: &Content) -> Result<RecipeOfFile, String> {
    let value: serde_json::Value = serde_json::from_str(text).map_err(|err| err.to_string())?;
    if value.get("machine").is_some() {
        return parse_machine_recipe(value, content).map(RecipeOfFile::Machine);
    }
    let file: RecipeFile = serde_json::from_value(value).map_err(|err| err.to_string())?;
    build(file, content).map(RecipeOfFile::Grid)
}

/// A shaped grid recipe made from something other than a recipe file (a material's tool form).
pub(crate) fn make_shaped(
    id: ContentId,
    station: Station,
    pattern: Vec<String>,
    key: BTreeMap<char, String>,
    result: ItemCount,
    seconds: f32,
    content: &Content,
) -> Result<Recipe, String> {
    build(RecipeFile { id, station, pattern: Some(pattern), key: Some(key), ingredients: None, result, seconds }, content)
}

fn build(file: RecipeFile, content: &Content) -> Result<Recipe, String> {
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

/// An item and a count from 1 to the most one slot of it can hold.
pub(super) fn check_count(entry: &ItemCount, content: &Content) -> Result<(), String> {
    let item = content.item(&entry.item).ok_or_else(|| format!("there is no item '{}'", entry.item))?;
    let most = slot_limit(item.stacking, LARGEST_STACK);
    if !(1..=most).contains(&entry.count) {
        return Err(format!("'count' must be from 1 to {most} (what one slot of '{}' holds), found {}", entry.item, entry.count));
    }
    Ok(())
}
