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
