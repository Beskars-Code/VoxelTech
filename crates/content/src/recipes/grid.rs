//! The 3x3 crafting grid: its cells, and how many crafts what it holds allows.

/// Cells on each side of the crafting grid.
pub const GRID_SIDE: usize = 3;

/// Cells in the crafting grid, numbered row by row from the top left.
pub const GRID_CELLS: usize = GRID_SIDE * GRID_SIDE;

/// The most crafts one request can queue.
pub const MOST_CRAFTS: u32 = 64;

/// What each cell of the crafting grid holds, row by row from the top left: an item's ID, or nothing.
pub type GridItems<'a> = [Option<&'a str>; GRID_CELLS];

/// How many crafts a grid that makes something allows: each craft takes one
/// item from every occupied cell, so the smallest of their counts, up to
/// `MOST_CRAFTS`. 0 for an empty grid.
pub fn crafts_allowed(occupied_counts: impl IntoIterator<Item = u32>) -> u32 {
    occupied_counts.into_iter().min().unwrap_or(0).min(MOST_CRAFTS)
}
