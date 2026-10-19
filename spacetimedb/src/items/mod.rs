//! Items on the server: containers (a backpack, a hotbar, a crafting grid,
//! what a player wears, later machines), the stacks in their slots, and the
//! only reducers that move them. Item types come from `definitions/items/`
//! and the blocks.

mod container;
mod creative;
mod grid;
mod hands;
mod moves;
mod starting;

pub use creative::require_creative;
pub use grid::{CraftingGrid, put_in_grid, return_grid, return_what_fits};
pub use hands::{count_carried, give_items, give_what_fits, hotbar_item, swap_one_in_hotbar, take_carried, take_from_slot, take_one_from_hotbar};
pub use starting::give_starting_containers;
