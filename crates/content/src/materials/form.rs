//! A form, from `definitions/forms/*.json`: one shape every material that lists it takes, after GregTech's prefixes
//! (an ingot, a gem, a pickaxe). `{material}` in its texts stands for the material.

use std::collections::BTreeMap;

use serde::Deserialize;

use super::material::MaterialColors;
use crate::content_id::{ContentId, valid_id_part, valid_namespaced};
use crate::effects::ShapeFile;
use crate::items::{StackFile, Stacking};
use crate::model::ModelDefinition;
use crate::tags::check_tag_id;

/// Stands for the material: its key in IDs and tags (`copper`), its name in names (`Copper`).
pub(crate) const MATERIAL: &str = "{material}";

/// Stands for the material's tool head (`tool.head`, an item or `#` and a tag) in a tool form's recipe.
pub(crate) const HEAD: &str = "{head}";

/// How long crafting a form's item takes when its recipe does not say.
const RECIPE_SECONDS: f32 = 1.0;

pub struct Form {
    pub id: ContentId,
    /// What players read, such as `{material} Ingot`.
    pub name: String,
    /// Its item's ID, such as `voxeltech:{material}_ingot`.
    pub item: String,
    /// The item tags its item joins, such as `c:ingots/{material}`.
    pub tags: Vec<String>,
    /// How its item stacks; a tool's stacks to 1.
    pub stacking: Stacking,
    /// Its icon, with the material's colors added as `dark`, `base` and `light`.
    model: ShapeFile,
    /// What its item does as a tool, for a tool form.
    pub tool: Option<FormTool>,
    /// How its item is crafted, for a tool form.
    pub(crate) recipe: Option<FormRecipe>,
}

/// A tool form's own part of its tool: its kind, and the damage it adds to the material's.
#[derive(Clone, Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct FormTool {
    pub kind: String,
    #[serde(default)]
    pub damage: f32,
}

/// A tool form's shaped recipe: `{head}` and `{material}` in `key` stand for the material's head and key.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct FormRecipe {
    pub pattern: Vec<String>,
    pub key: BTreeMap<char, String>,
    #[serde(default = "recipe_seconds")]
    pub seconds: f32,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct FormFile {
    id: ContentId,
    name: String,
    item: String,
    #[serde(default)]
    tags: Vec<String>,
    #[serde(default)]
    stack: StackFile,
    model: ShapeFile,
    #[serde(default)]
    tool: Option<FormTool>,
    #[serde(default)]
    recipe: Option<FormRecipe>,
}

fn recipe_seconds() -> f32 {
    RECIPE_SECONDS
}

impl Form {
    /// Its icon in a material's colors.
    pub(crate) fn model_in(&self, colors: &MaterialColors) -> Result<ModelDefinition, String> {
        self.model.check_with(&colors.model_colors()).map_err(|message| format!("form '{}' 'model': {message}", self.id))
    }
}

pub(crate) fn parse_form(text: &str) -> Result<Form, String> {
    let file: FormFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    check_texts(&file)?;
    file.model.check_with(&MaterialColors::GRAY.model_colors()).map_err(|message| format!("'model': {message}"))?;
    let stacking = check_tool_part(&file)?;
    Ok(Form { id: file.id, name: file.name, item: file.item, tags: file.tags, stacking, model: file.model, tool: file.tool, recipe: file.recipe })
}

/// The name, and the item ID and tags with `{material}` in them.
fn check_texts(file: &FormFile) -> Result<(), String> {
    if file.name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    if !file.item.contains(MATERIAL) || !valid_namespaced(&file.item.replace(MATERIAL, "material")) {
        return Err(format!("'item' must be an ID holding {MATERIAL}, such as 'voxeltech:{MATERIAL}_ingot', found '{}'", file.item));
    }
    for tag in &file.tags {
        check_tag_id(&tag.replace(MATERIAL, "material")).map_err(|message| format!("'tags': {message}"))?;
    }
    Ok(())
}

/// How its item stacks, once its tool and recipe are checked: a tool stacks to 1, and only a tool has a recipe.
fn check_tool_part(file: &FormFile) -> Result<Stacking, String> {
    let stacking = file.stack.check()?;
    match (&file.tool, &file.recipe) {
        (Some(tool), recipe) => {
            check_form_tool(tool, stacking)?;
            recipe.as_ref().map(check_recipe).transpose()?;
            Ok(Stacking::Single)
        }
        (None, Some(_)) => Err("only tool forms have a 'recipe' for now: it takes the material's tool head and station".to_string()),
        (None, None) => Ok(stacking),
    }
}

fn check_form_tool(tool: &FormTool, stacking: Stacking) -> Result<(), String> {
    if !valid_id_part(&tool.kind) {
        return Err("'tool.kind' uses only lowercase letters, digits and underscores, such as 'pickaxe'".to_string());
    }
    if !tool.damage.is_finite() {
        return Err("'tool.damage' must be a number".to_string());
    }
    if stacking != Stacking::Single {
        return Err("a tool stacks to 1: leave out 'stack'".to_string());
    }
    Ok(())
}

/// The recipe's own fields; its items and drawing are checked for each material that makes it.
fn check_recipe(recipe: &FormRecipe) -> Result<(), String> {
    if !(recipe.seconds.is_finite() && recipe.seconds >= 0.0) {
        return Err(format!("'recipe.seconds' must be 0 or more, found {}", recipe.seconds));
    }
    Ok(())
}
