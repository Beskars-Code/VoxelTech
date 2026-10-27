//! Moving items between slots. Clients only ask: these reducers check that
//! the caller may use both containers (their own, or a placed block's within
//! reach: `access.rs`) and that the target slot takes the item. A stack keeps
//! its wear wherever it goes, and joins another only of the same item at the
//! same wear, up to what the target container's slots hold. A change to a
//! machine's slots wakes it.

use spacetimedb::{ReducerContext, Table};

use super::access::{may_put, usable_container};
use super::container::{Container, ContainerKind, ItemStack, item_stack, own_container_of_kind, stack_at};
use super::filling::fill_where;
use crate::definitions::content;
use crate::machines::slots_changed;

/// Moves the stack in one slot to another: into an empty slot, onto the same
/// item (up to its stack size), or swapped with a different item.
#[spacetimedb::reducer]
pub fn move_stack(ctx: &ReducerContext, from_container: u64, from_slot: u32, to_container: u64, to_slot: u32) -> Result<(), String> {
    let from = usable_container(ctx, from_container)?;
    let to = usable_container(ctx, to_container)?;
    let stack = stack_at(ctx, from.id, from_slot).ok_or("that slot is empty")?;
    place(ctx, stack, &from, &to, to_slot)?;
    changed(ctx, &[&from, &to]);
    Ok(())
}

/// Sends the stack in a slot where it belongs: worn and hotbar items go to
/// the backpack; from the backpack, an item you can wear goes to its
/// equipment slot (swapping with what was worn) and anything else to the
/// hotbar; from the crafting grid, to the backpack, or the hotbar when it is
/// full; from a placed block's slots (a chest's, a furnace's), as much as fits
/// to the hotbar, then the backpack.
#[spacetimedb::reducer]
pub fn quick_move(ctx: &ReducerContext, container: u64, slot: u32) -> Result<(), String> {
    let from = usable_container(ctx, container)?;
    let stack = stack_at(ctx, from.id, slot).ok_or("that slot is empty")?;
    if from.is_block_container(ctx) {
        return take_out(ctx, stack, &from);
    }
    match from.kind {
        ContainerKind::Equipment | ContainerKind::Hotbar => store_in(ctx, stack, &from, ContainerKind::Backpack),
        ContainerKind::Backpack if content().worn_wearable(&stack.item).is_some() => wear(ctx, stack, &from),
        ContainerKind::Backpack => store_in(ctx, stack, &from, ContainerKind::Hotbar),
        ContainerKind::CraftingGrid => store_carried(ctx, stack, &from),
    }
}

/// Sends the stack in a slot of one container into another the caller may use (Shift-click between a block's
/// slots, such as a chest's or a furnace's, and the player's): onto its stacks of the same item at the same wear
/// first, then into its empty slots that take it. What does not fit stays; refused when nothing fits.
#[spacetimedb::reducer]
pub fn quick_move_into(ctx: &ReducerContext, container: u64, slot: u32, into: u64) -> Result<(), String> {
    let from = usable_container(ctx, container)?;
    let to = usable_container(ctx, into)?;
    if from.id == to.id {
        return Err("that stack is already there".to_string());
    }
    let stack = stack_at(ctx, from.id, slot).ok_or("that slot is empty")?;
    let count = stack.count;
    if move_what_fits(ctx, stack, &to).is_some_and(|left| left.count == count) {
        return Err("that does not fit there".to_string());
    }
    changed(ctx, &[&from, &to]);
    Ok(())
}

/// Sends what fits of a stack in a placed block's slot to the caller's hotbar, then their backpack.
fn take_out(ctx: &ReducerContext, stack: ItemStack, from: &Container) -> Result<(), String> {
    let count = stack.count;
    let hotbar = own_container_of_kind(ctx, ContainerKind::Hotbar)?;
    let backpack = own_container_of_kind(ctx, ContainerKind::Backpack)?;
    let left = move_what_fits(ctx, stack, &hotbar).and_then(|left| move_what_fits(ctx, left, &backpack));
    if left.is_some_and(|left| left.count == count) {
        return Err("your hotbar and backpack are full".to_string());
    }
    changed(ctx, &[from]);
    Ok(())
}

/// Moves what fits of a stack into a container: onto its stacks of the same item at the same wear, then into its
/// empty slots that take it. Gives what stayed behind, if any.
fn move_what_fits(ctx: &ReducerContext, stack: ItemStack, into: &Container) -> Option<ItemStack> {
    let largest = into.slot_limit(&stack.item).unwrap_or(1);
    let left = fill_where(ctx, into, &stack.item, stack.wear, largest, stack.count, |slot| may_put(ctx, into, slot, &stack.item));
    if left == 0 {
        ctx.db.item_stack().id().delete(stack.id);
        return None;
    }
    Some(ctx.db.item_stack().id().update(ItemStack { count: left, ..stack }))
}

/// Wakes the machines whose slots are among these containers.
fn changed(ctx: &ReducerContext, containers: &[&Container]) {
    for container in containers.iter().filter(|container| container.is_block_container(ctx)) {
        slots_changed(ctx, container.id);
    }
}

fn store_in(ctx: &ReducerContext, stack: ItemStack, from: &Container, kind: ContainerKind) -> Result<(), String> {
    let to = own_container_of_kind(ctx, kind)?;
    let slot = free_slot_for(ctx, &to, &stack).ok_or_else(|| format!("your {} is full", format!("{kind:?}").to_lowercase()))?;
    place(ctx, stack, from, &to, slot)
}

/// Puts a stack in the backpack, or the hotbar when the backpack has no room for it.
fn store_carried(ctx: &ReducerContext, stack: ItemStack, from: &Container) -> Result<(), String> {
    for kind in [ContainerKind::Backpack, ContainerKind::Hotbar] {
        let to = own_container_of_kind(ctx, kind)?;
        if let Some(slot) = free_slot_for(ctx, &to, &stack) {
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

/// The first slot holding the same item at the same wear with room left, or else the first empty one.
pub(super) fn free_slot_for(ctx: &ReducerContext, container: &Container, stack: &ItemStack) -> Option<u32> {
    let stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(container.id).collect();
    let largest = container.slot_limit(&stack.item).unwrap_or(1);
    let joins = |other: &&ItemStack| other.item == stack.item && other.wear == stack.wear && other.count < largest;
    let topped_up = stacks.iter().filter(joins).map(|other| other.slot).min();
    topped_up.or_else(|| empty_slot(&stacks, container))
}

/// The first slot of a container that none of its stacks fill.
fn empty_slot(stacks: &[ItemStack], container: &Container) -> Option<u32> {
    (0..container.size).find(|slot| stacks.iter().all(|stack| stack.slot != *slot))
}

/// Splits a stack: half of it, rounded down (at most what a slot there holds), moves to the first empty slot of the
/// same container, or of the other one you carry (backpack or hotbar) when that one is full; from a full crafting
/// grid, to the backpack; from a placed block's slots with no empty slot that takes it (a furnace's output), to the
/// hotbar. The bigger half stays where it was.
#[spacetimedb::reducer]
pub fn split_stack(ctx: &ReducerContext, container: u64, slot: u32) -> Result<(), String> {
    let from = usable_container(ctx, container)?;
    let stack = stack_at(ctx, from.id, slot).ok_or("that slot is empty")?;
    if stack.count < 2 {
        return Err("a single item cannot be split".to_string());
    }
    let (to, to_slot) = split_target(ctx, from.clone(), &stack.item)?;
    let moved = (stack.count / 2).min(to.slot_limit(&stack.item).unwrap_or(1));
    ctx.db.item_stack().insert(ItemStack { id: 0, container: to.id, slot: to_slot, item: stack.item.clone(), count: moved, wear: stack.wear });
    ctx.db.item_stack().id().update(ItemStack { count: stack.count - moved, ..stack });
    changed(ctx, &[&from, &to]);
    Ok(())
}

/// Where the split-off half of a stack of `item` goes: a container and its slot. A placed block's container is a
/// Backpack, so its other is the caller's hotbar.
fn split_target(ctx: &ReducerContext, from: Container, item: &str) -> Result<(Container, u32), String> {
    let stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(from.id).collect();
    if let Some(slot) = empty_slot(&stacks, &from).filter(|&slot| may_put(ctx, &from, slot, item)) {
        return Ok((from, slot));
    }
    let other = match from.kind {
        ContainerKind::Backpack => ContainerKind::Hotbar,
        ContainerKind::Hotbar | ContainerKind::CraftingGrid => ContainerKind::Backpack,
        ContainerKind::Equipment => return Err("there is no empty slot to split into".to_string()),
    };
    let to = own_container_of_kind(ctx, other)?;
    let to_stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(to.id).collect();
    let slot = empty_slot(&to_stacks, &to).ok_or("your backpack and hotbar are full")?;
    Ok((to, slot))
}

/// Puts a stack into a slot of `to`, which must take it: moves it (or what a slot there holds) when the slot is
/// empty, adds it to the same item at the same wear there, or swaps the two stacks.
fn place(ctx: &ReducerContext, stack: ItemStack, from: &Container, to: &Container, to_slot: u32) -> Result<(), String> {
    if to_slot >= to.size {
        return Err(format!("container {} has no slot {to_slot}", to.id));
    }
    if from.id == to.id && stack.slot == to_slot {
        return Ok(());
    }
    if !may_put(ctx, to, to_slot, &stack.item) {
        return Err(format!("{} does not fit in that slot", stack.item));
    }
    let largest = to.slot_limit(&stack.item).unwrap_or(1);
    match stack_at(ctx, to.id, to_slot) {
        None => move_into_empty(ctx, stack, to, to_slot, largest),
        Some(target) if target.item == stack.item && target.wear == stack.wear => merge(ctx, stack, target, largest),
        Some(target) => swap(ctx, stack, target, from, to),
    }
}

/// Moves a stack into an empty slot of `to`; what that slot cannot hold stays where it was.
fn move_into_empty(ctx: &ReducerContext, stack: ItemStack, to: &Container, to_slot: u32, largest: u32) -> Result<(), String> {
    let table = ctx.db.item_stack();
    if stack.count <= largest {
        table.id().update(ItemStack { container: to.id, slot: to_slot, ..stack });
        return Ok(());
    }
    table.insert(ItemStack { id: 0, container: to.id, slot: to_slot, item: stack.item.clone(), count: largest, wear: stack.wear });
    table.id().update(ItemStack { count: stack.count - largest, ..stack });
    Ok(())
}

/// Adds what fits of a stack to `target`, the same item at the same wear.
fn merge(ctx: &ReducerContext, stack: ItemStack, target: ItemStack, largest: u32) -> Result<(), String> {
    let table = ctx.db.item_stack();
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
    Ok(())
}

/// Swaps two stacks, when each fits in the other's slot.
fn swap(ctx: &ReducerContext, stack: ItemStack, target: ItemStack, from: &Container, to: &Container) -> Result<(), String> {
    if !may_put(ctx, from, stack.slot, &target.item) {
        return Err(format!("{} cannot swap into the slot you took {} from", target.item, stack.item));
    }
    let fits = |container: &Container, moving: &ItemStack| moving.count <= container.slot_limit(&moving.item).unwrap_or(1);
    if !fits(to, &stack) || !fits(from, &target) {
        return Err("those stacks are too big to swap".to_string());
    }
    let table = ctx.db.item_stack();
    let (from_slot, to_slot) = (stack.slot, target.slot);
    table.id().update(ItemStack { container: to.id, slot: to_slot, ..stack });
    table.id().update(ItemStack { container: from.id, slot: from_slot, ..target });
    Ok(())
}
