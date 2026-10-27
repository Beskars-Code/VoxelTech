//! Tags: named groups of items or of blocks, like modded Minecraft's
//! `c:ores/iron`, so recipes (and later machines) take "any planks" instead of
//! one item. Item tags live in `definitions/item_tags/`, block tags in
//! `definitions/block_tags/`; files with the same ID add up, so a mod adds to
//! `c:planks` with a file of its own. A tag can hold other tags (`#c:ores/iron`).

mod block_set;
mod build;
mod tag_file;

use std::collections::{BTreeMap, BTreeSet};

pub use block_set::BlockSet;
pub(crate) use build::build_tags;
pub(crate) use tag_file::check_tag_id;

/// What a tag groups: items (recipes, machines) or placed blocks (the look panel, later tools).
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum TagKind {
    Item,
    Block,
}

impl TagKind {
    pub const ALL: [TagKind; 2] = [TagKind::Item, TagKind::Block];

    /// The kind numbered `number`, its place in `ALL`, as the bridge passes it.
    pub fn from_number(number: u8) -> Option<Self> {
        Self::ALL.get(usize::from(number)).copied()
    }
}

/// One tag with its members worked out: item IDs for an item tag, variant IDs for a block tag.
#[derive(Debug)]
pub struct Tag {
    /// Such as `c:ores/iron`.
    pub id: String,
    /// What players read ("Iron Ores"); a tag without one is technical and shown only in debug views.
    pub name: Option<String>,
    pub members: BTreeSet<String>,
}

/// Every tag of both kinds, by ID.
#[derive(Debug, Default)]
pub struct Tags {
    items: BTreeMap<String, Tag>,
    blocks: BTreeMap<String, Tag>,
}

impl Tags {
    pub fn get(&self, kind: TagKind, id: &str) -> Option<&Tag> {
        self.of_kind(kind).get(id)
    }

    /// Every tag of a kind, in ID order.
    pub fn all(&self, kind: TagKind) -> impl Iterator<Item = &Tag> {
        self.of_kind(kind).values()
    }

    /// The tags holding an item (item tags) or a block variant (block tags), in ID order.
    pub fn holding<'a>(&'a self, kind: TagKind, member: &'a str) -> impl Iterator<Item = &'a Tag> {
        self.all(kind).filter(move |tag| tag.members.contains(member))
    }

    fn of_kind(&self, kind: TagKind) -> &BTreeMap<String, Tag> {
        match kind {
            TagKind::Item => &self.items,
            TagKind::Block => &self.blocks,
        }
    }
}
