//! The creative inventory: players in creative mode take any item, as many as
//! they like, and throw away what they no longer need.

use spacetimedb::{ReducerContext, Table};

use super::container::{ContainerKind, ItemStack, item_stack, own_container_of_kind, owned_container, stack_at};
use super::hands::give_items_starting_at;
use crate::definitions::content;
use crate::players::{GameMode, abilities_of};

/// Refuses a caller who is not in creative mode.
pub fn require_creative(ctx: &ReducerContext) -> Result<(), String> {
    if abilities_of(ctx, ctx.sender()).game_mode != GameMode::Creative {
        return Err("only players in creative mode can do this".to_string());
    }
    Ok(())
}

/// Gives a full stack, starting at the selected hotbar slot, then the rest of the hotbar and backpack.
#[spacetimedb::reducer]
pub fn creative_take(ctx: &ReducerContext, item: String, hotbar_slot: u32) -> Result<(), String> {
    require_creative(ctx)?;
    let stack = content().item(&item).ok_or_else(|| format!("there is no item {item}"))?.stack;
    let hotbar = own_container_of_kind(ctx, ContainerKind::Hotbar)?;
    if hotbar_slot >= hotbar.size {
        return Err(format!("the hotbar has no slot {hotbar_slot}"));
    }
    give_items_starting_at(ctx, ctx.sender(), &item, stack, hotbar_slot)
}

/// Takes an item from the creative list into a chosen slot, filling it without replacing another item.
#[spacetimedb::reducer]
pub fn creative_place(ctx: &ReducerContext, item: String, container: u64, slot: u32) -> Result<(), String> {
    require_creative(ctx)?;
    let largest = content().item(&item).ok_or_else(|| format!("there is no item {item}"))?.stack;
    let to = owned_container(ctx, container)?;
    if slot >= to.size {
        return Err(format!("container {} has no slot {slot}", to.id));
    }
    if !to.kind.accepts(slot, &item) {
        return Err(format!("{item} does not fit in that slot"));
    }
    if let Some(target) = stack_at(ctx, to.id, slot) {
        if target.item != item {
            return Err("that slot already holds another item".to_string());
        }
        ctx.db.item_stack().id().update(ItemStack { count: largest, ..target });
        return Ok(());
    }
    ctx.db.item_stack().insert(ItemStack { id: 0, container: to.id, slot, item, count: largest });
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
