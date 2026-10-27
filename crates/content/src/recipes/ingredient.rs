//! What one grid cell of a recipe takes: one item, or any item of an item tag
//! (`#c:planks`), so a recipe for sticks takes every kind of planks.

use crate::Content;
use crate::tags::TagKind;

#[derive(Clone, Debug)]
pub enum Ingredient {
    Item(String),
    /// Any item of a tag, worked out when the recipe loads.
    Tag {
        /// `#` and the tag's ID, as recipe files write it.
        label: String,
        /// The tag's items, in ID order: never empty.
        items: Vec<String>,
    },
}

impl Ingredient {
    /// An item's ID, or `#` and an item tag's ID.
    pub(super) fn parse(text: &str, content: &Content) -> Result<Self, String> {
        let Some(id) = text.strip_prefix('#') else {
            content.item(text).ok_or_else(|| format!("there is no item '{text}'"))?;
            return Ok(Self::Item(text.to_string()));
        };
        let tag = content.tags().get(TagKind::Item, id).ok_or_else(|| format!("there is no item tag '{id}'"))?;
        if tag.members.is_empty() {
            return Err(format!("item tag '{id}' holds no items"));
        }
        Ok(Self::Tag { label: text.to_string(), items: tag.members.iter().cloned().collect() })
    }

    /// Whether an item fills this cell.
    pub fn accepts(&self, item: &str) -> bool {
        self.items().iter().any(|known| known == item)
    }

    /// The items that fill it: the item itself, or the tag's in ID order.
    pub fn items(&self) -> &[String] {
        match self {
            Self::Item(item) => std::slice::from_ref(item),
            Self::Tag { items, .. } => items,
        }
    }

    /// How recipe files write it: the item's ID, or `#` and the tag's.
    pub fn label(&self) -> &str {
        match self {
            Self::Item(item) => item,
            Self::Tag { label, .. } => label,
        }
    }
}

/// Refuses a grid or machine recipe taking a tool, or a tag holding one: filling the grid and giving back a cancelled
/// craft do not keep a stack's wear, so a worn tool would come back as new.
pub(crate) fn check_no_tool_ingredients(content: &Content) -> Result<(), String> {
    let grid = content.recipes().map(|recipe| (&recipe.id, recipe.shape.ingredients().into_iter().map(|(ingredient, _)| ingredient).collect::<Vec<_>>()));
    let machine = content.machine_recipes().map(|recipe| (&recipe.id, recipe.inputs.iter().map(|input| &input.ingredient).collect::<Vec<_>>()));
    for (recipe, ingredients) in grid.chain(machine) {
        if let Some(tool) = first_tool(&ingredients, content) {
            return Err(format!("recipe '{recipe}' takes '{tool}': tools cannot be ingredients yet: their wear would be lost"));
        }
    }
    Ok(())
}

/// The first item one of the ingredients takes that is a tool.
fn first_tool<'a>(ingredients: &[&'a Ingredient], content: &Content) -> Option<&'a str> {
    let items = ingredients.iter().flat_map(|ingredient| ingredient.items()).map(String::as_str);
    items.into_iter().find(|item| content.item(item).is_some_and(|item| item.tool.is_some()))
}
