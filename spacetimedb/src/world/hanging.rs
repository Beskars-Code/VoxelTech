//! Blocks that hang on another (a torch on a wall, or a plant standing on a
//! block) go when it does: once a block is broken or replaced by one that is not
//! solid, whatever hung on it breaks too, and whatever hung on those (a stack of
//! sugar cane from where it is cut). A block taking several cells hangs by the
//! cell it was placed in, and breaks whole.

use content::Facing;
use spacetimedb::{Identity, ReducerContext};

use super::edit::{is_same_block, is_solid};
use super::facing::along;
use super::footprint::{Whole, remove_whole, whole_at};
use crate::items::give_what_fits;
use crate::world_items;

/// Breaks every block that hung on the blocks at `gone`, unless they are still solid, giving each to `finder`
/// (the player who broke them, in survival); one that does not fit in their inventory drops where it stood.
/// Returns the cells it emptied.
pub(super) fn break_hanging(ctx: &ReducerContext, world_id: u32, mut gone: Vec<[i64; 3]>, finder: Option<Identity>) -> Result<Vec<[i64; 3]>, String> {
    let mut broken = Vec::new();
    while let Some(support) = gone.pop() {
        if is_solid(ctx, world_id, support) {
            continue;
        }
        for facing in Facing::ALL {
            if let Some(hanging) = hanging_on(ctx, world_id, support, facing)
                && !(hanging.block.stacks() && is_same_block(ctx, world_id, support, hanging.block))
            {
                let emptied = remove_whole(ctx, world_id, &hanging);
                broken.extend_from_slice(&emptied);
                gone.extend(emptied);
                give(ctx, world_id, finder, &hanging)?;
            }
        }
    }
    Ok(broken)
}

/// The block next to `support` along `facing` when it hangs on `support`: it faces that way and was placed there.
fn hanging_on(ctx: &ReducerContext, world_id: u32, support: [i64; 3], facing: Facing) -> Option<Whole> {
    let at = along(support, facing, 1);
    let whole = whole_at(ctx, world_id, at)?;
    (whole.block.hangs() && whole.facing == facing && whole.origin == at).then_some(whole)
}

/// Gives a broken block to `finder`, or drops it where it stood when it does not fit, so a full inventory never
/// stops a player digging the ground under grass.
fn give(ctx: &ReducerContext, world_id: u32, finder: Option<Identity>, broken: &Whole) -> Result<(), String> {
    let Some(player) = finder else { return Ok(()) };
    let item = broken.variant.id.as_str();
    if give_what_fits(ctx, player, item, 1)? > 0 {
        let [x, y, z] = broken.origin;
        world_items::spawn(ctx, world_id, [x as f64 + 0.5, y as f64, z as f64 + 0.5], item, 1, None);
    }
    Ok(())
}
