//! Tags for the game's screens: what a tag holds (a recipe slot taking `#c:planks` cycles through its items, the
//! item search finds them) and which tags hold an item or a block (tooltips, the look panel).

use content::{Tag, TagKind};

use crate::gameplay::VtGameplay;
use crate::{VtText, borrowed, text};

/// One tag: its ID (`c:ores/iron`) and the name players read, an empty text for a technical tag.
#[repr(C)]
pub struct VtTag {
    id: VtText,
    name: VtText,
}

/// How many items (kind 0) or block variants (kind 1) a tag holds; 0 for no such tag.
///
/// # Safety
/// `gameplay` must be live and `tag` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_tag_member_count(gameplay: *const VtGameplay, kind: u8, tag: VtText) -> u32 {
    find(unsafe { &*gameplay }, kind, &unsafe { text(&tag) }).map_or(0, |tag| tag.members.len() as u32)
}

/// Member N of a tag, in ID order. Its text lives as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live, `tag` must point at live UTF-8 bytes of its length, and `index` be below its member count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_tag_member(gameplay: *const VtGameplay, kind: u8, tag: VtText, index: u32) -> VtText {
    let member = find(unsafe { &*gameplay }, kind, &unsafe { text(&tag) }).and_then(|tag| tag.members.iter().nth(index as usize));
    borrowed(member.map_or("", String::as_str))
}

/// How many tags of a kind hold an item (kind 0) or a block variant (kind 1).
///
/// # Safety
/// `gameplay` must be live and `member` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_tags_holding_count(gameplay: *const VtGameplay, kind: u8, member: VtText) -> u32 {
    let member = unsafe { text(&member) };
    TagKind::from_number(kind).map_or(0, |kind| unsafe { &*gameplay }.content.tags().holding(kind, &member).count() as u32)
}

/// Tag N, in ID order, of those holding an item or a block variant. Its texts live as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live, `member` must point at live UTF-8 bytes of its length, and `index` be below their count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_tag_holding(gameplay: *const VtGameplay, kind: u8, member: VtText, index: u32) -> VtTag {
    let member = unsafe { text(&member) };
    let tags = unsafe { &*gameplay }.content.tags();
    vt_tag_of(TagKind::from_number(kind).and_then(|kind| tags.holding(kind, &member).nth(index as usize)))
}

/// How many tags of a kind there are, for searching by tag.
///
/// # Safety
/// `gameplay` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_tag_count(gameplay: *const VtGameplay, kind: u8) -> u32 {
    TagKind::from_number(kind).map_or(0, |kind| unsafe { &*gameplay }.content.tags().all(kind).count() as u32)
}

/// Tag N of a kind, in ID order. Its texts live as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live and `index` below the kind's tag count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_tag(gameplay: *const VtGameplay, kind: u8, index: u32) -> VtTag {
    let tags = unsafe { &*gameplay }.content.tags();
    vt_tag_of(TagKind::from_number(kind).and_then(|kind| tags.all(kind).nth(index as usize)))
}

/// A tag's ID and name, or empty texts for none.
fn vt_tag_of(tag: Option<&Tag>) -> VtTag {
    VtTag { id: borrowed(tag.map_or("", |tag| tag.id.as_str())), name: borrowed(tag.and_then(|tag| tag.name.as_deref()).unwrap_or("")) }
}

fn find<'a>(gameplay: &'a VtGameplay, kind: u8, id: &str) -> Option<&'a Tag> {
    gameplay.content.tags().get(TagKind::from_number(kind)?, id)
}

