//! Bookmarks: the items and recipes a player pinned in the recipe browser to
//! find them again. Each player reads only their own through `my_bookmark`.

use spacetimedb::{Identity, ReducerContext, SpacetimeType, Table, ViewContext};

use crate::definitions::content;

/// The most bookmarks one player keeps.
const MOST_BOOKMARKS: usize = 64;

/// What a bookmark points at.
#[derive(SpacetimeType, Clone, Copy, PartialEq, Eq, Debug)]
pub enum BookmarkKind {
    Item,
    Recipe,
}

#[spacetimedb::table(accessor = bookmark)]
pub struct Bookmark {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub owner: Identity,
    pub kind: BookmarkKind,
    /// The item's or the recipe's ID.
    pub target: String,
    /// A player's bookmarks show in this order, lowest first.
    pub position: u32,
}

/// The bookmarks of whoever is asking.
#[spacetimedb::view(accessor = my_bookmark, public)]
fn my_bookmark(ctx: &ViewContext) -> Vec<Bookmark> {
    ctx.db.bookmark().owner().filter(ctx.sender()).collect()
}

/// Bookmarks an item or a recipe, after your other bookmarks.
#[spacetimedb::reducer]
pub fn add_bookmark(ctx: &ReducerContext, kind: BookmarkKind, target: String) -> Result<(), String> {
    check_exists(kind, &target)?;
    let bookmarks: Vec<Bookmark> = ctx.db.bookmark().owner().filter(ctx.sender()).collect();
    if bookmarks.iter().any(|bookmark| bookmark.kind == kind && bookmark.target == target) {
        return Err(format!("{target} is already bookmarked"));
    }
    if bookmarks.len() >= MOST_BOOKMARKS {
        return Err(format!("you can keep at most {MOST_BOOKMARKS} bookmarks"));
    }
    let position = bookmarks.iter().map(|bookmark| bookmark.position + 1).max().unwrap_or(0);
    ctx.db.bookmark().insert(Bookmark { id: 0, owner: ctx.sender(), kind, target, position });
    Ok(())
}

#[spacetimedb::reducer]
pub fn remove_bookmark(ctx: &ReducerContext, kind: BookmarkKind, target: String) -> Result<(), String> {
    let bookmark = ctx
        .db
        .bookmark()
        .owner()
        .filter(ctx.sender())
        .find(|bookmark| bookmark.kind == kind && bookmark.target == target)
        .ok_or_else(|| format!("{target} is not bookmarked"))?;
    ctx.db.bookmark().id().delete(bookmark.id);
    Ok(())
}

fn check_exists(kind: BookmarkKind, target: &str) -> Result<(), String> {
    let exists = match kind {
        BookmarkKind::Item => content().item(target).is_some(),
        BookmarkKind::Recipe => content().recipe(target).is_some(),
    };
    if !exists {
        return Err(format!("there is no {} {target}", format!("{kind:?}").to_lowercase()));
    }
    Ok(())
}
