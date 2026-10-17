//! Blocks that hang on another (a torch on a wall, or standing on a block) go
//! when it does: once a block is broken or replaced by one that is not solid,
//! whatever hung on it breaks too, and whatever hung on those. A block taking
//! several cells hangs by the cell it was placed in, and breaks whole.

use content::Facing;
use spacetimedb::{Identity, ReducerContext};

use super::edit::is_solid;
use super::facing::along;
use super::footprint::{Whole, remove_whole, whole_at};
use crate::items::give_items;

/// Breaks every block that hung on the blocks at `gone`, unless they are still solid, giving each to `finder`
/// (the player who broke them, in survival). Refused, with nothing broken, when they do not fit in the finder's inventory.
pub(super) fn break_hanging(ctx: &ReducerContext, world_id: u32, mut gone: Vec<[i64; 3]>, finder: Option<Identity>) -> Result<(), String> {
    while let Some(support) = gone.pop() {
        if is_solid(ctx, world_id, support) {
            continue;
        }
        for facing in Facing::ALL {
            if let Some(hanging) = hanging_on(ctx, world_id, support, facing) {
                give(ctx, finder, hanging.variant.id.as_str())?;
                gone.extend(remove_whole(ctx, world_id, &hanging));
            }
        }
    }
    Ok(())
}

/// The block next to `support` along `facing` when it hangs on `support`: it faces that way and was placed there.
fn hanging_on(ctx: &ReducerContext, world_id: u32, support: [i64; 3], facing: Facing) -> Option<Whole> {
    let at = along(support, facing, 1);
    let whole = whole_at(ctx, world_id, at)?;
    (whole.block.hangs() && whole.facing == facing && whole.origin == at).then_some(whole)
}

fn give(ctx: &ReducerContext, finder: Option<Identity>, item: &str) -> Result<(), String> {
    match finder {
        Some(player) => give_items(ctx, player, item, 1),
        None => Ok(()),
    }
}
