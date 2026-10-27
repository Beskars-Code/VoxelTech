//! What a player holds: the hotbar item they place a block from, the items
//! crafting counts, takes, gives and puts back, and what they drop and pick
//! up. Items given keep their wear, and join only stacks of the same item at
//! the same wear.

use spacetimedb::{Identity, ReducerContext, Table};

use super::container::{Container, ContainerKind, ItemStack, container_of_kind, item_stack, owned_container, stack_at};
use super::filling::{fill, known_limit, room_for};
use crate::definitions::content;

/// Items taken out of a slot.
pub struct Taken {
    pub item: String,
    pub count: u32,
    pub wear: u32,
}

/// The item in a hotbar slot, without taking it.
pub fn hotbar_item(ctx: &ReducerContext, player: Identity, slot: u32) -> Result<String, String> {
    let hotbar = container_of_kind(ctx, player, ContainerKind::Hotbar)?;
    stack_at(ctx, hotbar.id, slot).map(|stack| stack.item).ok_or_else(|| "that hotbar slot is empty".to_string())
}

/// Takes one item from a hotbar slot and returns which item it was.
pub fn take_one_from_hotbar(ctx: &ReducerContext, player: Identity, slot: u32) -> Result<String, String> {
    let hotbar = container_of_kind(ctx, player, ContainerKind::Hotbar)?;
    let stack = stack_at(ctx, hotbar.id, slot).ok_or("that hotbar slot is empty")?;
    let item = stack.item.clone();
    if stack.count > 1 {
        ctx.db.item_stack().id().update(ItemStack { count: stack.count - 1, ..stack });
    } else {
        ctx.db.item_stack().id().delete(stack.id);
    }
    Ok(item)
}

/// Swaps one item in a hotbar slot for one `becomes` (a water bucket for an empty one): in that slot when it was the
/// last there, so the player still holds it, otherwise wherever it fits. Returns how many did not fit (0 or 1).
pub fn swap_one_in_hotbar(ctx: &ReducerContext, player: Identity, slot: u32, becomes: &str) -> Result<u32, String> {
    let hotbar = container_of_kind(ctx, player, ContainerKind::Hotbar)?;
    let stack = stack_at(ctx, hotbar.id, slot).ok_or("that hotbar slot is empty")?;
    if stack.count == 1 {
        ctx.db.item_stack().id().update(ItemStack { item: becomes.to_string(), wear: 0, ..stack });
        return Ok(0);
    }
    take_one_from_hotbar(ctx, player, slot)?;
    give_what_fits(ctx, player, becomes, 1, 0)
}

/// How many of an item a player carries in their backpack and hotbar together, at any wear.
pub fn count_carried(ctx: &ReducerContext, player: Identity, item: &str) -> Result<u32, String> {
    let mut total = 0;
    for container in carried_containers(ctx, player)? {
        total += ctx.db.item_stack().container().filter(container.id).filter(|stack| stack.item == item).map(|stack| stack.count).sum::<u32>();
    }
    Ok(total)
}

/// Takes `count` of an item from a player's backpack first, then their
/// hotbar, so what they hold ready goes last. Takes all of them or none.
pub fn take_carried(ctx: &ReducerContext, player: Identity, item: &str, count: u32) -> Result<(), String> {
    let carried = count_carried(ctx, player, item)?;
    if carried < count {
        let name = content().item(item).map_or(item, |found| found.name.as_str());
        return Err(format!("you need {count} {name} and carry {carried}"));
    }
    let mut left = count;
    for container in carried_containers(ctx, player)? {
        let stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(container.id).filter(|stack| stack.item == item).collect();
        for stack in stacks {
            left -= take_from(ctx, stack, left);
        }
    }
    Ok(())
}

/// Takes up to `count` items from one stack; returns how many it took.
pub fn take_from(ctx: &ReducerContext, stack: ItemStack, count: u32) -> u32 {
    let taken = count.min(stack.count);
    if taken == stack.count {
        ctx.db.item_stack().id().delete(stack.id);
    } else if taken > 0 {
        ctx.db.item_stack().id().update(ItemStack { count: stack.count - taken, ..stack });
    }
    taken
}

/// A player's backpack and hotbar, in the order items are taken from them.
fn carried_containers(ctx: &ReducerContext, player: Identity) -> Result<[Container; 2], String> {
    Ok([container_of_kind(ctx, player, ContainerKind::Backpack)?, container_of_kind(ctx, player, ContainerKind::Hotbar)?])
}

/// Gives a player items at a wear (0 for new ones), filling their hotbar first, then their backpack.
/// Gives all of them or none: refused when they do not fit.
pub fn give_items(ctx: &ReducerContext, player: Identity, item: &str, count: u32, wear: u32) -> Result<(), String> {
    put_all(ctx, &given_containers(ctx, player)?, item, count, wear, None)
}

/// Gives new items to the selected hotbar slot first, then the rest of the hotbar and backpack, without replacing items.
pub(super) fn give_items_starting_at(ctx: &ReducerContext, player: Identity, item: &str, count: u32, slot: u32) -> Result<(), String> {
    put_all(ctx, &given_containers(ctx, player)?, item, count, 0, Some(slot))
}

/// Gives a player as many items at a wear as fit, filling their hotbar first, then their backpack; returns how many
/// did not fit.
pub fn give_what_fits(ctx: &ReducerContext, player: Identity, item: &str, count: u32, wear: u32) -> Result<u32, String> {
    let mut left = count;
    for container in &given_containers(ctx, player)? {
        left = fill(ctx, container, item, wear, known_limit(container, item)?, left);
    }
    Ok(left)
}

/// A player's hotbar and backpack, in the order items given to them fill them.
fn given_containers(ctx: &ReducerContext, player: Identity) -> Result<[Container; 2], String> {
    Ok([container_of_kind(ctx, player, ContainerKind::Hotbar)?, container_of_kind(ctx, player, ContainerKind::Backpack)?])
}

/// Takes one item, or the whole stack, out of a slot of one of the caller's containers.
pub fn take_from_slot(ctx: &ReducerContext, container: u64, slot: u32, whole_stack: bool) -> Result<Taken, String> {
    let container = owned_container(ctx, container)?;
    let stack = stack_at(ctx, container.id, slot).ok_or("that slot is empty")?;
    let (item, wear) = (stack.item.clone(), stack.wear);
    let count = if whole_stack { stack.count } else { 1 };
    Ok(Taken { item, count: take_from(ctx, stack, count), wear })
}

/// Puts items at a wear away in a player's backpack first, then their hotbar, such as what was left in the crafting
/// grid. All of them or none: refused when they do not fit.
pub(super) fn store_items(ctx: &ReducerContext, player: Identity, item: &str, count: u32, wear: u32) -> Result<(), String> {
    put_all(ctx, &carried_containers(ctx, player)?, item, count, wear, None)
}

/// Puts as many items at a wear as fit away in a player's backpack first, then their hotbar; returns how many did not
/// fit.
pub(super) fn store_what_fits(ctx: &ReducerContext, player: Identity, item: &str, count: u32, wear: u32) -> Result<u32, String> {
    let mut left = count;
    for container in &carried_containers(ctx, player)? {
        left = fill(ctx, container, item, wear, known_limit(container, item)?, left);
    }
    Ok(left)
}

/// Puts all the items in the containers, in order, or none when they do not fit.
fn put_all(ctx: &ReducerContext, containers: &[Container], item: &str, count: u32, wear: u32, first_slot: Option<u32>) -> Result<(), String> {
    let mut room = 0;
    for container in containers {
        room += room_for(ctx, container, item, wear, known_limit(container, item)?);
    }
    if room < count {
        return Err("your hotbar and backpack are full".to_string());
    }
    let mut left = match first_slot {
        Some(slot) => fill_slot(ctx, &containers[0], slot, item, wear, known_limit(&containers[0], item)?, count),
        None => count,
    };
    for container in containers {
        left = fill(ctx, container, item, wear, known_limit(container, item)?, left);
    }
    Ok(())
}

fn fill_slot(ctx: &ReducerContext, container: &Container, slot: u32, item: &str, wear: u32, largest: u32, count: u32) -> u32 {
    match stack_at(ctx, container.id, slot) {
        Some(stack) if stack.item == item && stack.wear == wear => {
            let added = count.min(largest.saturating_sub(stack.count));
            ctx.db.item_stack().id().update(ItemStack { count: stack.count + added, ..stack });
            count - added
        }
        Some(_) => count,
        None => {
            let added = count.min(largest);
            ctx.db.item_stack().insert(ItemStack { id: 0, container: container.id, slot, item: item.to_string(), count: added, wear });
            count - added
        }
    }
}
