//! Materials, after GregTech: one file in `definitions/materials/` per substance
//! (copper, coal). Its forms (`definitions/forms/`: an ingot, a gem, a pickaxe)
//! make its items, the tags they join and its tool recipes; its ore makes a
//! variant of `voxeltech:ore`; what that ore smelts into makes a furnace recipe.
//! A new metal is one material file; a new shape every material can take (a
//! plate, a dust) is one form file.

mod form;
mod generate;
mod material;

use std::collections::BTreeMap;

pub use form::{Form, FormTool};
pub(crate) use form::parse_form;
pub(crate) use generate::{form_items, form_tags, smelting_recipes, tool_recipes};
pub use material::{Material, MaterialColors, MaterialTool, Ore};

use crate::blocks::AddedVariant;
use crate::content_error::ContentError;
use crate::content_id::ContentId;
use material::ORE_BLOCK;

/// Reads the material files, by ID, and the ore variants they add to the ore block.
pub(crate) fn load_materials(files: Vec<(String, String)>, forms: &BTreeMap<ContentId, Form>) -> Result<(BTreeMap<ContentId, Material>, Vec<AddedVariant>), ContentError> {
    let mut materials = BTreeMap::new();
    let mut ores = Vec::new();
    for (label, text) in files {
        let (material, layer) = material::parse_material(&text, forms).map_err(|message| ContentError::new(&label, message))?;
        if materials.contains_key(&material.id) {
            return Err(ContentError::new(&label, format!("ID '{}' is already used by another material", material.id)));
        }
        if let (Some(ore), Some(layer)) = (&material.ore, layer) {
            ores.push(AddedVariant { label: label.clone(), block: ORE_BLOCK.to_string(), key: material.key.clone(), layer, harvest_level: Some(ore.harvest) });
        }
        materials.insert(material.id.clone(), material);
    }
    Ok((materials, ores))
}
