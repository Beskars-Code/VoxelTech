//! Blocks that hang on another (a torch on a wall, or a plant standing on a
//! block) go when it does: once a block is broken or replaced by one that is not
//! solid, whatever hung on it breaks too, and whatever hung on those (a stack of
//! sugar cane from where it is cut). A block taking several cells hangs by the
//! cell it was placed in, and breaks whole. In survival each one drops what it
//! drops where it stood, whatever the breaker holds.

use content::Facing;
use spacetimedb::ReducerContext;

use super::body::center_of;
use super::edit::{is_same_block, is_solid, remove_block};
use super::facing::along;
use super::footprint::{Whole, whole_at};
use crate::world_items::spawn_loot;

/// Breaks every block that hung on the blocks at `gone`, unless they are still solid; with `drops` (a survival
/// player broke them) each leaves its drops on the ground where it stood. Returns the cells it emptied.
pub(super) fn break_hanging(ctx: &ReducerContext, world_id: u32, mut gone: Vec<[i64; 3]>, drops: bool) -> Vec<[i64; 3]> {
    let mut broken = Vec::new();
    while let Some(support) = gone.pop() {
        if is_solid(ctx, world_id, support) {
            continue;
        }
        for hanging in going_with(ctx, world_id, support) {
            let emptied = remove_block(ctx, world_id, &hanging);
            broken.extend_from_slice(&emptied);
            gone.extend(emptied);
            if drops {
                spawn_loot(ctx, world_id, center_of(hanging.origin), &hanging.variant.drops);
            }
        }
    }
    broken
}

/// The blocks hanging on `support` that go with it, one facing at a time: a stacking block (sugar cane) on a block
/// of its own kind stays.
fn going_with(ctx: &ReducerContext, world_id: u32, support: [i64; 3]) -> impl Iterator<Item = Whole> {
    Facing::ALL
        .into_iter()
        .filter_map(move |facing| hanging_on(ctx, world_id, support, facing))
        .filter(move |hanging| !(hanging.block.stacks() && is_same_block(ctx, world_id, support, hanging.block)))
}

/// The block next to `support` along `facing` when it hangs on `support`: it faces that way and was placed there.
fn hanging_on(ctx: &ReducerContext, world_id: u32, support: [i64; 3], facing: Facing) -> Option<Whole> {
    let at = along(support, facing, 1);
    let whole = whole_at(ctx, world_id, at)?;
    (whole.block.hangs() && whole.facing == facing && whole.origin == at).then_some(whole)
}
