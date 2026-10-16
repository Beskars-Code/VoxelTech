//! Blocks that hang on another (a torch on a wall, or standing on a block) go
//! when it does: once a block is broken or replaced by one that is not solid,
//! whatever hung on it breaks too, and whatever hung on those.

use content::Facing;
use spacetimedb::{Identity, ReducerContext};

use super::edit::{block_of, is_solid};
use super::facing::along;
use super::section::{block_at, facing_at, set_block};
use crate::items::give_items;

/// Breaks every block that hung on the block at `at`, unless it is still solid, giving each to `finder`
/// (the player who broke it, in survival). Refused, with nothing broken, when they do not fit in the finder's inventory.
pub(super) fn break_hanging(ctx: &ReducerContext, world_id: u32, at: [i64; 3], finder: Option<Identity>) -> Result<(), String> {
    let mut gone = vec![at];
    while let Some(support) = gone.pop() {
        if is_solid(ctx, world_id, support) {
            continue;
        }
        for facing in Facing::ALL {
            let hanging = along(support, facing, 1);
            if let Some(item) = hanging_item(ctx, world_id, hanging, facing) {
                give(ctx, finder, item)?;
                set_block(ctx, world_id, hanging, 0, Facing::Up);
                gone.push(hanging);
            }
        }
    }
    Ok(())
}

/// The item of the block at `at` when it hangs on the block behind it facing `facing`.
fn hanging_item(ctx: &ReducerContext, world_id: u32, at: [i64; 3], facing: Facing) -> Option<&'static str> {
    let (variant, block) = block_of(ctx, block_at(ctx, world_id, at))?;
    (block.hangs() && facing_at(ctx, world_id, at) == facing).then_some(variant.id.as_str())
}

fn give(ctx: &ReducerContext, finder: Option<Identity>, item: &str) -> Result<(), String> {
    match finder {
        Some(player) => give_items(ctx, player, item, 1),
        None => Ok(()),
    }
}
