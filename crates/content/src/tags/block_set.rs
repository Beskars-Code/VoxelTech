//! Blocks named by ID, variant ID or block tag, as creature files (what a cow grazes on) and block placing rules
//! (what a plant stands on) name them.

use std::collections::BTreeSet;

use serde::Deserialize;

use super::TagKind;
use crate::Content;

/// Blocks named by ID, variant ID or tag (`#c:leaves`), worked out to their
/// variants once every block and tag is loaded.
#[derive(Clone, Default, Deserialize)]
#[serde(from = "Vec<String>")]
pub struct BlockSet {
    names: Vec<String>,
    variants: BTreeSet<String>,
}

impl From<Vec<String>> for BlockSet {
    fn from(names: Vec<String>) -> Self {
        Self { names, variants: BTreeSet::new() }
    }
}

impl BlockSet {
    /// Whether the block variant `variant` is one of these.
    pub fn contains(&self, variant: &str) -> bool {
        self.variants.contains(variant)
    }

    pub fn is_empty(&self) -> bool {
        self.names.is_empty()
    }

    pub(crate) fn resolve(&mut self, content: &Content) -> Result<(), String> {
        for name in &self.names {
            match name.strip_prefix('#') {
                Some(tag) => {
                    let tag = content.tags().get(TagKind::Block, tag).ok_or_else(|| format!("there is no block tag '{name}'"))?;
                    self.variants.extend(tag.members.iter().cloned());
                }
                None => match (content.block(name), content.variant(name)) {
                    (Some(block), _) => self.variants.extend(block.variants.iter().map(|variant| variant.id.to_string())),
                    (None, Some(variant)) => {
                        self.variants.insert(variant.id.to_string());
                    }
                    (None, None) => return Err(format!("there is no block or variant '{name}'")),
                },
            }
        }
        Ok(())
    }
}
