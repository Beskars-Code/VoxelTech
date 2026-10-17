//! The creative inventory: players in creative mode take any item, as many as
//! they like, and throw away what they no longer need.

use spacetimedb::{ReducerContext, Table};

use super::container::{ContainerKind, ItemStack, item_stack, own_container_of_kind, owned_container, stack_at};
use crate::definitions::content;
use crate::players::{GameMode, abilities_of};

/// Refuses a caller who is not in creative mode.
pub fn require_creative(ctx: &ReducerContext) -> Result<(), String> {
    if abilities_of(ctx, ctx.sender()).game_mode != GameMode::Creative {
        return Err("only players in creative mode can do this".to_string());
    }
    Ok(())
}

/// Puts a full stack of any item into a hotbar slot, replacing what was there.
#[spacetimedb::reducer]
pub fn creative_take(ctx: &ReducerContext, item: String, hotbar_slot: u32) -> Result<(), String> {
    require_creative(ctx)?;
    let stack = content().item(&item).ok_or_else(|| format!("there is no item {item}"))?.stack;
    let hotbar = own_container_of_kind(ctx, ContainerKind::Hotbar)?;
    if hotbar_slot >= hotbar.size {
        return Err(format!("the hotbar has no slot {hotbar_slot}"));
    }
    if let Some(old) = stack_at(ctx, hotbar.id, hotbar_slot) {
        ctx.db.item_stack().id().delete(old.id);
    }
    ctx.db.item_stack().insert(ItemStack { id: 0, container: hotbar.id, slot: hotbar_slot, item, count: stack });
    Ok(())
}

/// Throws away the stack in one of your slots.
#[spacetimedb::reducer]
pub fn creative_clear(ctx: &ReducerContext, container: u64, slot: u32) -> Result<(), String> {
    require_creative(ctx)?;
    let container = owned_container(ctx, container)?;
    let stack = stack_at(ctx, container.id, slot).ok_or("that slot is empty")?;
    ctx.db.item_stack().id().delete(stack.id);
    Ok(())
}
