//! What materials make once everything they name is loaded: their forms' items, the tags those join, their tool
//! recipes and their ores' smelting recipes. Each looks to every reader like one written in a file.

use super::form::{Form, HEAD, MATERIAL};
use super::material::Material;
use crate::Content;
use crate::content_error::ContentError;
use crate::content_id::ContentId;
use crate::harvest::Tool;
use crate::items::ItemType;
use crate::recipes::{ItemCount, MachineRecipe, Recipe, make_machine_recipe, make_shaped};

/// The machine ores smelt in.
const SMELTER: &str = "voxeltech:furnace";

/// How long smelting one ore takes, in seconds.
const SMELT_SECONDS: f32 = 10.0;

/// Every form's item for every material that takes it, with the file it comes from (for errors).
pub(crate) fn form_items(content: &Content) -> Result<Vec<(String, ItemType)>, ContentError> {
    let mut items = Vec::new();
    for (material, form) in made(content) {
        let label = source(material, form);
        let item = form_item(material, form).map_err(|message| ContentError::new(&label, message))?;
        items.push((label, item));
    }
    Ok(items)
}

/// Each form item's item tags, as (tag, item, file it comes from).
pub(crate) fn form_tags(content: &Content) -> Vec<(String, String, String)> {
    let mut tags = Vec::new();
    for (material, form) in made(content) {
        let item = item_id(material, form);
        tags.extend(form.tags.iter().map(|tag| (tag.replace(MATERIAL, &material.key), item.clone(), source(material, form))));
    }
    tags
}

/// Each tool form's recipe for every material that takes it, with the file it comes from.
pub(crate) fn tool_recipes(content: &Content) -> Result<Vec<(String, Recipe)>, ContentError> {
    let mut recipes = Vec::new();
    for (material, form) in made(content).filter(|(_, form)| form.recipe.is_some()) {
        let label = source(material, form);
        let recipe = tool_recipe(material, form, content).map_err(|message| ContentError::new(&label, message))?;
        recipes.push((label, recipe));
    }
    Ok(recipes)
}

/// A furnace recipe for every ore that smelts into something, with the file it comes from.
pub(crate) fn smelting_recipes(content: &Content) -> Result<Vec<(String, MachineRecipe)>, ContentError> {
    let mut recipes = Vec::new();
    for material in content.materials() {
        let Some(ore) = &material.ore else { continue };
        let Some(smelts_into) = &ore.smelts_into else { continue };
        let label = format!("materials ({})", material.id);
        let (namespace, _) = material.id.as_str().split_once(':').expect("a valid ID has a namespace");
        let id = ContentId::try_from(format!("{namespace}:smelt_{}_ore", material.key)).map_err(|message| ContentError::new(&label, message))?;
        let input = ItemCount { item: ore.variant.clone(), count: 1 };
        let output = ItemCount { item: smelts_into.clone(), count: 1 };
        let recipe = make_machine_recipe(id, SMELTER, vec![input], vec![output], SMELT_SECONDS, content);
        recipes.push((label.clone(), recipe.map_err(|message| ContentError::new(&label, format!("'ore.smelts_into': {message}")))?));
    }
    Ok(recipes)
}

/// Every material with each form it takes, in ID order and then the order its file lists them.
fn made(content: &Content) -> impl Iterator<Item = (&Material, &Form)> {
    content.materials().flat_map(move |material| material.forms.iter().map(move |form| (material, content.form(form.as_str()).expect("checked at load"))))
}

fn source(material: &Material, form: &Form) -> String {
    format!("materials ({}, form {})", material.id, form.id)
}

fn item_id(material: &Material, form: &Form) -> String {
    form.item.replace(MATERIAL, &material.key)
}

fn form_item(material: &Material, form: &Form) -> Result<ItemType, String> {
    let tool = form.tool.as_ref().map(|form_tool| {
        let stats = material.tool.as_ref().expect("checked at load: a material with a tool form has 'tool'");
        Tool { kind: form_tool.kind.clone(), harvest: stats.harvest, speed: stats.speed, durability: stats.durability, damage: stats.damage + form_tool.damage }
    });
    if tool.as_ref().is_some_and(|tool| tool.damage < 0.0) {
        return Err(format!("the material's 'tool.damage' and the form's add up to less than 0 for '{}'", form.id));
    }
    let fuel = if tool.is_some() { None } else { material.fuel };
    Ok(ItemType {
        id: item_id(material, form),
        name: form.name.replace(MATERIAL, &material.name),
        stacking: form.stacking,
        wear: None,
        places: None,
        model: Some(form.model_in(&material.colors)?),
        spawns: None,
        fluid: None,
        tool,
        fuel,
    })
}

/// The form's recipe with the material's head and key in its `key`, crafted where the material's tools are.
fn tool_recipe(material: &Material, form: &Form, content: &Content) -> Result<Recipe, String> {
    let recipe = form.recipe.as_ref().expect("listed for its recipe");
    let stats = material.tool.as_ref().expect("checked at load: a material with a tool form has 'tool'");
    let key = recipe.key.iter().map(|(symbol, value)| (*symbol, value.replace(HEAD, &stats.head).replace(MATERIAL, &material.key))).collect();
    let item = item_id(material, form);
    let id = ContentId::try_from(item.clone())?;
    make_shaped(id, stats.station, recipe.pattern.clone(), key, ItemCount { item, count: 1 }, recipe.seconds, content).map_err(|message| format!("form '{}' 'recipe': {message}", form.id))
}
