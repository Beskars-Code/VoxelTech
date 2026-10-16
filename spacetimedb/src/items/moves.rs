//! Moving items between slots. Clients only ask: these reducers check that
//! the caller owns both containers and that the target slot accepts the item.

use spacetimedb::{ReducerContext, Table};

use super::container::{
    Container, ContainerKind, ItemStack, item_stack, own_container_of_kind, owned_container, stack_at,
};
use crate::definitions::content;

/// Moves the stack in one slot to another: into an empty slot, onto the same
/// item (up to its stack size), or swapped with a different item.
#[spacetimedb::reducer]
pub fn move_stack(ctx: &ReducerContext, from_container: u64, from_slot: u32, to_container: u64, to_slot: u32) -> Result<(), String> {
    let from = owned_container(ctx, from_container)?;
    let to = owned_container(ctx, to_container)?;
    let stack = stack_at(ctx, from.id, from_slot).ok_or("that slot is empty")?;
    place(ctx, stack, &from, &to, to_slot)
}

/// Sends the stack in a slot where it belongs: worn and hotbar items go to
/// the backpack; from the backpack, an item you can wear goes to its
/// equipment slot (swapping with what was worn) and anything else to the
/// hotbar; from the crafting grid, to the backpack, or the hotbar when it is full.
#[spacetimedb::reducer]
pub fn quick_move(ctx: &ReducerContext, container: u64, slot: u32) -> Result<(), String> {
    let from = owned_container(ctx, container)?;
    let stack = stack_at(ctx, from.id, slot).ok_or("that slot is empty")?;
    match from.kind {
        ContainerKind::Equipment | ContainerKind::Hotbar => store_in(ctx, stack, &from, ContainerKind::Backpack),
        ContainerKind::Backpack if content().worn_wearable(&stack.item).is_some() => wear(ctx, stack, &from),
        ContainerKind::Backpack => store_in(ctx, stack, &from, ContainerKind::Hotbar),
        ContainerKind::CraftingGrid => store_carried(ctx, stack, &from),
    }
}

fn store_in(ctx: &ReducerContext, stack: ItemStack, from: &Container, kind: ContainerKind) -> Result<(), String> {
    let to = own_container_of_kind(ctx, kind)?;
    let slot = free_slot_for(ctx, &to, &stack.item).ok_or_else(|| format!("your {} is full", format!("{kind:?}").to_lowercase()))?;
    place(ctx, stack, from, &to, slot)
}

/// Puts a stack in the backpack, or the hotbar when the backpack has no room for it.
fn store_carried(ctx: &ReducerContext, stack: ItemStack, from: &Container) -> Result<(), String> {
    for kind in [ContainerKind::Backpack, ContainerKind::Hotbar] {
        let to = own_container_of_kind(ctx, kind)?;
        if let Some(slot) = free_slot_for(ctx, &to, &stack.item) {
            return place(ctx, stack, from, &to, slot);
        }
    }
    Err("your backpack and hotbar are full".to_string())
}

fn wear(ctx: &ReducerContext, stack: ItemStack, from: &Container) -> Result<(), String> {
    let player = content().player_entity();
    let wearable = content()
        .worn_wearable(&stack.item)
        .filter(|wearable| wearable.entity == player.id)
        .ok_or_else(|| format!("you cannot wear {}", stack.item))?;
    let slot = player.equipment.slots.iter().position(|slot| slot == &wearable.slot).ok_or_else(|| format!("you cannot wear {}", stack.item))?;
    let equipment = own_container_of_kind(ctx, ContainerKind::Equipment)?;
    place(ctx, stack, from, &equipment, slot as u32)
}

/// The first slot holding the same item with room left, or else the first empty one.
pub(super) fn free_slot_for(ctx: &ReducerContext, container: &Container, item: &str) -> Option<u32> {
    let stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(container.id).collect();
    let largest = content().item(item).map_or(1, |item| item.stack);
    let topped_up = stacks.iter().filter(|stack| stack.item == item && stack.count < largest).map(|stack| stack.slot).min();
    topped_up.or_else(|| empty_slot(&stacks, container))
}

/// The first slot of a container that none of its stacks fill.
fn empty_slot(stacks: &[ItemStack], container: &Container) -> Option<u32> {
    (0..container.size).find(|slot| stacks.iter().all(|stack| stack.slot != *slot))
}

/// Splits a stack: half of it, rounded down, moves to the first empty slot of
/// the same container, or of the other one you carry (backpack or hotbar)
/// when that one is full; from a full crafting grid, to the backpack. The
/// bigger half stays where it was.
#[spacetimedb::reducer]
pub fn split_stack(ctx: &ReducerContext, container: u64, slot: u32) -> Result<(), String> {
    let from = owned_container(ctx, container)?;
    let stack = stack_at(ctx, from.id, slot).ok_or("that slot is empty")?;
    if stack.count < 2 {
        return Err("a single item cannot be split".to_string());
    }
    let (to_container, to_slot) = split_target(ctx, &from)?;
    let moved = stack.count / 2;
    ctx.db.item_stack().insert(ItemStack { id: 0, container: to_container, slot: to_slot, item: stack.item.clone(), count: moved });
    ctx.db.item_stack().id().update(ItemStack { count: stack.count - moved, ..stack });
    Ok(())
}

/// Where the split-off half goes, as (container, slot).
fn split_target(ctx: &ReducerContext, from: &Container) -> Result<(u64, u32), String> {
    let stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(from.id).collect();
    if let Some(slot) = empty_slot(&stacks, from) {
        return Ok((from.id, slot));
    }
    let other = match from.kind {
        ContainerKind::Backpack => ContainerKind::Hotbar,
        ContainerKind::Hotbar | ContainerKind::CraftingGrid => ContainerKind::Backpack,
        ContainerKind::Equipment => return Err("there is no empty slot to split into".to_string()),
    };
    let to = own_container_of_kind(ctx, other)?;
    let to_stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(to.id).collect();
    let slot = empty_slot(&to_stacks, &to).ok_or("your backpack and hotbar are full")?;
    Ok((to.id, slot))
}

/// Puts a stack into a slot of `to`, which must accept it: moves it when the
/// slot is empty, adds it to the same item there, or swaps the two stacks.
fn place(ctx: &ReducerContext, stack: ItemStack, from: &Container, to: &Container, to_slot: u32) -> Result<(), String> {
    if to_slot >= to.size {
        return Err(format!("container {} has no slot {to_slot}", to.id));
    }
    if from.id == to.id && stack.slot == to_slot {
        return Ok(());
    }
    if !to.kind.accepts(to_slot, &stack.item) {
        return Err(format!("{} does not fit in that slot", stack.item));
    }
    let table = ctx.db.item_stack();
    match stack_at(ctx, to.id, to_slot) {
        None => {
            table.id().update(ItemStack { container: to.id, slot: to_slot, ..stack });
        }
        Some(target) if target.item == stack.item => {
            let largest = content().item(&stack.item).map_or(1, |item| item.stack);
            let moved = stack.count.min(largest.saturating_sub(target.count));
            if moved == 0 {
                return Err("that slot is full".to_string());
            }
            table.id().update(ItemStack { count: target.count + moved, ..target });
            if moved == stack.count {
                table.id().delete(stack.id);
            } else {
                table.id().update(ItemStack { count: stack.count - moved, ..stack });
            }
        }
        Some(target) => {
            if !from.kind.accepts(stack.slot, &target.item) {
                return Err(format!("{} cannot swap into the slot you took {} from", target.item, stack.item));
            }
            let (from_slot, from_container) = (stack.slot, stack.container);
            table.id().update(ItemStack { container: to.id, slot: to_slot, ..stack });
            table.id().update(ItemStack { container: from_container, slot: from_slot, ..target });
        }
    }
    Ok(())
}
