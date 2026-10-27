//! Putting items in any container: onto its stacks of the same item at the same wear first, then into its empty
//! slots, each up to what one of its slots holds (`Container::slot_limit`). What a player is given (`hands.rs`),
//! what a machine makes (`machines/`) and what a player moves in bulk (`moves.rs`) all go in this way.

use spacetimedb::{ReducerContext, Table};

use super::container::{Container, ItemStack, item_stack};

/// Puts as many of an item at a wear as fit in a container; returns how many did not fit. Refuses an item no longer
/// in the definitions.
pub fn put_in(ctx: &ReducerContext, container: &Container, item: &str, count: u32, wear: u32) -> Result<u32, String> {
    Ok(fill(ctx, container, item, wear, known_limit(container, item)?, count))
}

/// Whether all these new items (wear 0) fit in a container together, such as one run of a machine's outputs.
pub fn all_fit(ctx: &ReducerContext, container: &Container, items: &[(&str, u32)]) -> bool {
    let stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(container.id).collect();
    let mut empty = container.size.saturating_sub(stacks.len() as u32);
    for (item, count) in merged(items) {
        let Some(largest) = container.slot_limit(item) else { return false };
        let slots = count.saturating_sub(topping(&stacks, item, 0, largest)).div_ceil(largest);
        if slots > empty {
            return false;
        }
        empty -= slots;
    }
    true
}

/// The same items with the counts of one item listed twice added up.
fn merged<'a>(items: &[(&'a str, u32)]) -> Vec<(&'a str, u32)> {
    let mut merged: Vec<(&str, u32)> = Vec::new();
    for &(item, count) in items {
        match merged.iter_mut().find(|(known, _)| *known == item) {
            Some((_, total)) => *total += count,
            None => merged.push((item, count)),
        }
    }
    merged
}

/// How many of an item one slot of a container holds, refusing an item no longer in the definitions.
pub(super) fn known_limit(container: &Container, item: &str) -> Result<u32, String> {
    container.slot_limit(item).ok_or_else(|| format!("there is no item {item}"))
}

/// How many more of the item at a wear fit in a container.
pub(super) fn room_for(ctx: &ReducerContext, container: &Container, item: &str, wear: u32, largest: u32) -> u32 {
    let stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(container.id).collect();
    let empty = container.size.saturating_sub(stacks.len() as u32);
    topping(&stacks, item, wear, largest) + empty * largest
}

/// How many more of the item at a wear its stacks there take before they are full.
fn topping(stacks: &[ItemStack], item: &str, wear: u32, largest: u32) -> u32 {
    stacks.iter().filter(|stack| stack.item == item && stack.wear == wear).map(|stack| largest.saturating_sub(stack.count)).sum()
}

/// Puts up to `count` items at a wear into a container, topping up stacks of the same item and wear first; returns
/// how many are left.
pub(super) fn fill(ctx: &ReducerContext, container: &Container, item: &str, wear: u32, largest: u32, count: u32) -> u32 {
    fill_where(ctx, container, item, wear, largest, count, |_| true)
}

/// Like `fill`, into the slots `takes` accepts alone.
pub(super) fn fill_where(
    ctx: &ReducerContext,
    container: &Container,
    item: &str,
    wear: u32,
    largest: u32,
    mut count: u32,
    takes: impl Fn(u32) -> bool,
) -> u32 {
    let stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(container.id).collect();
    for stack in stacks.iter().filter(|stack| stack.item == item && stack.wear == wear && stack.count < largest && takes(stack.slot)) {
        let added = count.min(largest - stack.count);
        ctx.db.item_stack().id().update(ItemStack { count: stack.count + added, ..stack.clone() });
        count -= added;
    }
    for slot in (0..container.size).filter(|slot| stacks.iter().all(|stack| stack.slot != *slot)) {
        if count == 0 {
            break;
        }
        if !takes(slot) {
            continue;
        }
        let added = count.min(largest);
        ctx.db.item_stack().insert(ItemStack { id: 0, container: container.id, slot, item: item.to_string(), count: added, wear });
        count -= added;
    }
    count
}
