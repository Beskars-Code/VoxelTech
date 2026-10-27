//! A player's crafting grid as items: the stacks in its 9 cells, taking from
//! them when crafts start, filling it, and putting its items back in the
//! backpack and hotbar. What the grid makes is for `crafting/` to decide.

use content::{GRID_CELLS, GridItems, crafts_allowed};
use spacetimedb::{Identity, ReducerContext, Table};

use super::container::{Container, ContainerKind, ItemStack, container_of_kind, item_stack};
use super::hands::{store_items, store_what_fits, take_from};
use crate::definitions::content;

/// The stack in each cell of a player's crafting grid, row by row from the top left.
pub struct CraftingGrid {
    container: Container,
    cells: [Option<ItemStack>; GRID_CELLS],
}

impl CraftingGrid {
    /// A player's crafting grid as it is now.
    pub fn of(ctx: &ReducerContext, player: Identity) -> Result<Self, String> {
        let grid = container_of_kind(ctx, player, ContainerKind::CraftingGrid)?;
        let mut cells: [Option<ItemStack>; GRID_CELLS] = Default::default();
        for stack in ctx.db.item_stack().container().filter(grid.id) {
            let slot = stack.slot as usize;
            cells[slot] = Some(stack);
        }
        Ok(Self { container: grid, cells })
    }

    /// How many of an item one of its cells holds; `None` for an item no longer in the definitions.
    pub fn slot_limit(&self, item: &str) -> Option<u32> {
        self.container.slot_limit(item)
    }

    /// Each cell's item, to find the recipe it makes.
    pub fn items(&self) -> GridItems<'_> {
        self.cells.each_ref().map(|cell| cell.as_ref().map(|stack| stack.item.as_str()))
    }

    /// How many crafts the grid allows when it makes something.
    pub fn crafts_allowed(&self) -> u32 {
        crafts_allowed(self.cells.iter().flatten().map(|stack| stack.count))
    }

    /// Takes `count` items from every occupied cell; each holds at least that many.
    pub fn take_from_each(self, ctx: &ReducerContext, count: u32) {
        for stack in self.cells.into_iter().flatten() {
            take_from(ctx, stack, count);
        }
    }
}

/// Puts everything in a player's crafting grid back in their backpack, then
/// their hotbar. All of it or none: refused when it does not fit. An item
/// removed from the definitions stays in the grid.
pub fn return_grid(ctx: &ReducerContext, player: Identity) -> Result<(), String> {
    for stack in known_stacks(ctx, player)? {
        store_items(ctx, player, &stack.item, stack.count, stack.wear).map_err(|reason| format!("no room to empty the crafting grid: {reason}"))?;
        ctx.db.item_stack().id().delete(stack.id);
    }
    Ok(())
}

/// Puts what fits of a player's crafting grid back in their backpack, then
/// their hotbar; the rest stays in the grid, as does an item removed from the definitions.
pub fn return_what_fits(ctx: &ReducerContext, player: Identity) -> Result<(), String> {
    for stack in known_stacks(ctx, player)? {
        let left = store_what_fits(ctx, player, &stack.item, stack.count, stack.wear)?;
        if left == 0 {
            ctx.db.item_stack().id().delete(stack.id);
        } else {
            ctx.db.item_stack().id().update(ItemStack { count: left, ..stack });
        }
    }
    Ok(())
}

/// Puts `count` of each cell's item in a player's crafting grid. The items
/// come from the caller: this only places them. Refused while the grid still
/// holds something, such as an item removed from the definitions.
pub fn put_in_grid(ctx: &ReducerContext, player: Identity, layout: &GridItems, count: u32) -> Result<(), String> {
    let grid = container_of_kind(ctx, player, ContainerKind::CraftingGrid)?;
    if let Some(left) = ctx.db.item_stack().container().filter(grid.id).next() {
        return Err(format!("your crafting grid still holds {}, an item that no longer exists", left.item));
    }
    for (slot, item) in layout.iter().enumerate() {
        if let Some(item) = item {
            ctx.db.item_stack().insert(ItemStack { id: 0, container: grid.id, slot: slot as u32, item: item.to_string(), count, wear: 0 });
        }
    }
    Ok(())
}

/// The stacks in a player's crafting grid whose items still exist.
fn known_stacks(ctx: &ReducerContext, player: Identity) -> Result<impl Iterator<Item = ItemStack>, String> {
    let cells = CraftingGrid::of(ctx, player)?.cells;
    Ok(cells.into_iter().flatten().filter(|stack| content().item(&stack.item).is_some()))
}
