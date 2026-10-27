//! A material, from `definitions/materials/*.json`: a substance (copper, coal) with its colors, the forms it takes,
//! its ore, its tool stats and how long its items burn.

use std::collections::BTreeMap;

use serde::Deserialize;

use super::form::Form;
use crate::blocks::{VariantFile, check_fuel};
use crate::content_id::ContentId;
use crate::model::{Rgb, parse_hex};
use crate::recipes::Station;

/// The block whose variants materials' ores are: `voxeltech:ore/<material>`.
pub(crate) const ORE_BLOCK: &str = "voxeltech:ore";

pub struct Material {
    pub id: ContentId,
    /// The name part of its ID (`copper`), which names everything it makes.
    pub key: String,
    /// What players read, such as `Copper`.
    pub name: String,
    pub colors: MaterialColors,
    /// The forms it takes, in the order its file lists them.
    pub forms: Vec<ContentId>,
    pub ore: Option<Ore>,
    /// What its tools do, for a material with a tool form.
    pub tool: Option<MaterialTool>,
    /// Seconds each of its items that is not a tool burns as fuel (coal).
    pub fuel: Option<f32>,
}

/// A material's three colors, which its forms' models paint with as `dark`, `base` and `light`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct MaterialColors {
    pub dark: Rgb,
    pub base: Rgb,
    pub light: Rgb,
}

/// Its ore: the variant `voxeltech:ore/<key>` (the ore block's `harvest.tool` at this level), and what it smelts into.
pub struct Ore {
    /// The variant's ID, such as `voxeltech:ore/copper`.
    pub variant: String,
    /// The harvest level its block's tool needs for it to drop.
    pub harvest: u32,
    /// The item one ore smelts into in a furnace, such as `voxeltech:copper_ingot`.
    pub smelts_into: Option<String>,
}

/// What its tools do: every tool form makes one with these, adding its own damage.
#[derive(Clone, Debug)]
pub struct MaterialTool {
    pub harvest: u32,
    pub speed: f32,
    pub durability: u32,
    pub damage: f32,
    /// The item, or `#` and an item tag, that fills `{head}` in tool forms' recipes.
    pub head: String,
    /// Where its tools are crafted.
    pub station: Station,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct MaterialFile {
    id: ContentId,
    name: String,
    colors: ColorsFile,
    #[serde(default)]
    forms: Vec<String>,
    #[serde(default)]
    ore: Option<OreFile>,
    #[serde(default)]
    tool: Option<ToolFile>,
    #[serde(default)]
    fuel: Option<f32>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ColorsFile {
    dark: String,
    base: String,
    light: String,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct OreFile {
    harvest: u32,
    #[serde(default)]
    smelts_into: Option<String>,
    /// The ore variant's layer, as a block file's variant: name, colors, steps, details, glow, surface.
    variant: VariantFile,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ToolFile {
    harvest: u32,
    speed: f32,
    durability: u32,
    damage: f32,
    head: String,
    station: Station,
}

impl MaterialColors {
    /// Stands in for a material's colors where a form is checked on its own.
    pub(crate) const GRAY: MaterialColors = MaterialColors { dark: [64, 64, 64], base: [128, 128, 128], light: [192, 192, 192] };

    /// The colors as a form's model names them.
    pub(crate) fn model_colors(&self) -> BTreeMap<String, String> {
        let hex = |[r, g, b]: Rgb| format!("#{r:02x}{g:02x}{b:02x}");
        [("dark", self.dark), ("base", self.base), ("light", self.light)].into_iter().map(|(name, rgb)| (name.to_string(), hex(rgb))).collect()
    }
}

/// A material and, when it has an ore, its variant's layer for the ore block.
pub(crate) fn parse_material(text: &str, forms: &BTreeMap<ContentId, Form>) -> Result<(Material, Option<VariantFile>), String> {
    let file: MaterialFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    let colors = check_name_and_colors(&file)?;
    let (namespace, key) = file.id.as_str().split_once(':').expect("a valid ID has a namespace");
    let (material_forms, tool) = check_forms_and_tool(&file.forms, file.tool, namespace, forms)?;
    file.fuel.map(check_fuel).transpose()?;
    let (ore, layer) = split_ore(file.ore, key)?;
    let material = Material { key: key.to_string(), id: file.id, name: file.name, colors, forms: material_forms, ore, tool, fuel: file.fuel };
    Ok((material, layer))
}

/// Its name, and its three colors.
fn check_name_and_colors(file: &MaterialFile) -> Result<MaterialColors, String> {
    if file.name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    let color = |name: &str, hex: &str| parse_hex(hex).ok_or_else(|| format!("'colors.{name}': '{hex}' is not a '#rrggbb' color"));
    let colors = &file.colors;
    Ok(MaterialColors { dark: color("dark", &colors.dark)?, base: color("base", &colors.base)?, light: color("light", &colors.light)? })
}

/// The forms it takes and its tool stats, which a material has exactly when it takes a tool form.
fn check_forms_and_tool(
    names: &[String],
    tool: Option<ToolFile>,
    namespace: &str,
    forms: &BTreeMap<ContentId, Form>,
) -> Result<(Vec<ContentId>, Option<MaterialTool>), String> {
    let found = check_forms(names, namespace, forms)?;
    let takes_tool_form = found.iter().any(|form| forms[form].tool.is_some());
    match (takes_tool_form, tool) {
        (false, None) => Ok((found, None)),
        (false, Some(_)) => Err("'tool' is for a material with a tool form in 'forms'".to_string()),
        (true, None) => Err("a material with a tool form in 'forms' needs 'tool'".to_string()),
        (true, Some(tool)) => Ok((found, Some(check_tool(tool)?))),
    }
}

/// Its ore, as the material keeps it, and the ore variant's layer for the ore block.
fn split_ore(ore: Option<OreFile>, key: &str) -> Result<(Option<Ore>, Option<VariantFile>), String> {
    let Some(ore) = ore else { return Ok((None, None)) };
    if ore.variant.harvest.is_some() {
        return Err("'ore.variant': set its harvest level with 'ore.harvest'".to_string());
    }
    let variant = format!("{ORE_BLOCK}/{key}");
    Ok((Some(Ore { variant, harvest: ore.harvest, smelts_into: ore.smelts_into }), Some(ore.variant)))
}

/// Each form name is a form in the material's namespace (`ingot` is `voxeltech:ingot`), listed once.
fn check_forms(names: &[String], namespace: &str, forms: &BTreeMap<ContentId, Form>) -> Result<Vec<ContentId>, String> {
    let mut found: Vec<ContentId> = Vec::new();
    for name in names {
        let id = format!("{namespace}:{name}");
        let form = forms.get(id.as_str()).ok_or_else(|| format!("'forms': there is no form '{id}'"))?;
        if found.contains(&form.id) {
            return Err(format!("'forms': '{name}' is listed twice"));
        }
        found.push(form.id.clone());
    }
    Ok(found)
}

fn check_tool(file: ToolFile) -> Result<MaterialTool, String> {
    if !(file.speed.is_finite() && file.speed > 0.0) {
        return Err(format!("'tool.speed' must be above 0, found {}", file.speed));
    }
    if file.durability == 0 {
        return Err("'tool.durability' must be at least 1 use".to_string());
    }
    if !(file.damage.is_finite() && file.damage >= 0.0) {
        return Err(format!("'tool.damage' must be 0 or more, found {}", file.damage));
    }
    let ToolFile { harvest, speed, durability, damage, head, station } = file;
    Ok(MaterialTool { harvest, speed, durability, damage, head, station })
}
