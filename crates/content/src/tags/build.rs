//! Turns tag files into tags: files with the same ID add up, block tags marked
//! `items` also make their item tag, and tags inside tags are worked out once.

use std::collections::{BTreeMap, BTreeSet};

use super::tag_file::read_tag_file;
use super::{Tag, TagKind, Tags};
use crate::Content;
use crate::content_error::ContentError;

/// Every file adding to one tag, before its members are worked out.
#[derive(Default)]
struct Draft {
    name: Option<String>,
    /// Each value with the file that gave it, for errors.
    values: Vec<(String, String)>,
    /// Block tags only: whether it also makes its item tag.
    items: bool,
}

/// Item tags check their members against `content`'s items, block tags against its blocks and variants.
/// `generated` adds items to item tags as (tag, item, the file that made it), as materials' forms do.
pub(crate) fn build_tags(
    item_files: Vec<(String, String)>,
    block_files: Vec<(String, String)>,
    generated: Vec<(String, String, String)>,
    content: &Content,
) -> Result<Tags, ContentError> {
    let mut item_drafts = drafts(item_files, TagKind::Item)?;
    add_generated(&mut item_drafts, generated);
    let block_drafts = drafts(block_files, TagKind::Block)?;
    let blocks = resolve_all(&block_drafts, |value| block_members(value, content))?;
    for (id, draft) in block_drafts.iter().filter(|(_, draft)| draft.items) {
        let item_draft = item_drafts.entry(id.clone()).or_default();
        item_draft.name = item_draft.name.take().or_else(|| draft.name.clone());
        let label = format!("block_tags ({id})");
        item_draft.values.extend(blocks[id].members.iter().map(|variant| (variant.clone(), label.clone())));
    }
    let items = resolve_all(&item_drafts, |value| item_member(value, content))?;
    Ok(Tags { items, blocks })
}

/// Adds generated members (tag, item, the file that made it) to the item tags' drafts.
fn add_generated(drafts: &mut BTreeMap<String, Draft>, generated: Vec<(String, String, String)>) {
    for (tag, item, label) in generated {
        drafts.entry(tag).or_default().values.push((item, label));
    }
}

/// The files of one kind, added up by tag ID.
fn drafts(files: Vec<(String, String)>, kind: TagKind) -> Result<BTreeMap<String, Draft>, ContentError> {
    let mut drafts: BTreeMap<String, Draft> = BTreeMap::new();
    for (label, text) in files {
        let file = read_tag_file(&text).map_err(|message| ContentError::new(&label, message))?;
        if file.items && kind == TagKind::Item {
            return Err(ContentError::new(&label, "'items' is for block tags: it makes the item tag of the same ID"));
        }
        let draft = drafts.entry(file.id.clone()).or_default();
        if let (Some(known), Some(name)) = (&draft.name, &file.name)
            && known != name
        {
            return Err(ContentError::new(&label, format!("tag '{}' is already named '{known}' by another file", file.id)));
        }
        draft.name = draft.name.take().or(file.name);
        draft.items |= file.items;
        draft.values.extend(file.values.into_iter().map(|value| (value, label.clone())));
    }
    Ok(drafts)
}

/// Every tag's members, with the tags it holds worked out; refuses a tag holding itself, even through others.
fn resolve_all(
    drafts: &BTreeMap<String, Draft>,
    member: impl Fn(&str) -> Result<Vec<String>, String>,
) -> Result<BTreeMap<String, Tag>, ContentError> {
    let mut resolver = Resolver { drafts, member, done: BTreeMap::new(), path: Vec::new() };
    for id in drafts.keys() {
        resolver.resolve(id, id)?;
    }
    let done = resolver.done;
    Ok(done.into_iter().map(|(id, members)| (id.clone(), Tag { name: drafts[&id].name.clone(), id, members })).collect())
}

/// Works out tags one at a time, remembering those done and the tags being worked out (to find a tag holding itself).
struct Resolver<'a, F> {
    drafts: &'a BTreeMap<String, Draft>,
    member: F,
    done: BTreeMap<String, BTreeSet<String>>,
    path: Vec<String>,
}

impl<F: Fn(&str) -> Result<Vec<String>, String>> Resolver<'_, F> {
    /// A tag's members; `label` is the file that named it, for errors.
    fn resolve(&mut self, id: &str, label: &str) -> Result<BTreeSet<String>, ContentError> {
        if let Some(members) = self.done.get(id) {
            return Ok(members.clone());
        }
        if self.path.iter().any(|known| known == id) {
            return Err(ContentError::new(label, format!("tag '{id}' holds itself through {}", self.path.join(" > "))));
        }
        self.path.push(id.to_string());
        let mut members = BTreeSet::new();
        for (value, label) in &self.drafts[id].values {
            members.extend(self.value_members(value, label)?);
        }
        self.path.pop();
        self.done.insert(id.to_string(), members.clone());
        Ok(members)
    }

    /// What one value adds: another tag's members, or an item's or block's.
    fn value_members(&mut self, value: &str, label: &str) -> Result<BTreeSet<String>, ContentError> {
        match value.strip_prefix('#') {
            Some(inner) if self.drafts.contains_key(inner) => self.resolve(inner, label),
            Some(inner) => Err(ContentError::new(label, format!("'values': there is no tag '{inner}' of this kind"))),
            None => Ok((self.member)(value).map_err(|message| ContentError::new(label, format!("'values': {message}")))?.into_iter().collect()),
        }
    }
}

fn item_member(value: &str, content: &Content) -> Result<Vec<String>, String> {
    content.item(value).map(|item| vec![item.id.clone()]).ok_or_else(|| format!("there is no item '{value}'"))
}

/// A block's variants, or one variant.
fn block_members(value: &str, content: &Content) -> Result<Vec<String>, String> {
    if let Some(block) = content.block(value) {
        return Ok(block.variants.iter().map(|variant| variant.id.to_string()).collect());
    }
    content.variant(value).map(|variant| vec![variant.id.to_string()]).ok_or_else(|| format!("there is no block or variant '{value}'"))
}
