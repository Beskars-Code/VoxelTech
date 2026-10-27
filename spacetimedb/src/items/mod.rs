//! Items on the server: containers (a backpack, a hotbar, a crafting grid,
//! what a player wears, a placed block's slots), the stacks in their slots,
//! and the only reducers that move them. Item types come from
//! `definitions/items/` and the blocks.

mod access;
mod container;
mod creative;
mod filling;
mod grid;
mod hands;
mod moves;
mod starting;
mod tools;

pub use container::{Container, ItemStack, add_block_container, find_container, remove_container, stacks_in};
pub use creative::require_creative;
pub use filling::{all_fit, put_in};
pub use grid::{CraftingGrid, put_in_grid, return_grid, return_what_fits};
pub use hands::{count_carried, give_items, give_what_fits, hotbar_item, swap_one_in_hotbar, take_carried, take_from, take_from_slot, take_one_from_hotbar};
pub use starting::give_starting_containers;
pub use tools::{HeldTool, held_tool};
