//! Which open cells reach the sky, and how much sky light each gets. Light falls straight down
//! through air at full strength and through liquid one level per cell, then spreads to the
//! neighbors one level less per cell, as Minecraft's sky light does, so cave mouths and the
//! ground under overhangs get darker. Open cells that connect to the sky stay open however dark;
//! caves sealed off inside the tile do not, and their faces are left out.

use crate::blocks::Solidity;
use crate::cells::{Cells, LAYER, SIDE};

pub(crate) const FULL: u8 = 15;

pub(crate) struct Light {
    /// Sky light by padded index, 0 to 15.
    pub level: Vec<u8>,
    /// Whether a cell is air or liquid connected to the sky.
    pub open: Vec<bool>,
}

impl Light {
    pub fn spread(cells: &Cells, cancelled: &dyn Fn() -> bool) -> Option<Self> {
        let (mut level, queue) = fall_from_sky(cells);
        if cancelled() {
            return None;
        }
        let mut open = vec![false; cells.solidity.len()];
        for &index in &queue {
            open[index as usize] = true;
        }
        spread_light(cells, &mut level, queue.clone());
        if cancelled() {
            return None;
        }
        flood_open(cells, &mut open, queue);
        Some(Self { level, open })
    }
}

/// Light falling straight down each column from the top of the padded grid: full strength through air, one level less
/// per liquid cell, and stopping at the first solid cell. Returns the levels and the cells it reached.
fn fall_from_sky(cells: &Cells) -> (Vec<u8>, Vec<u32>) {
    let rows = cells.padded_rows();
    let mut level = vec![0u8; cells.solidity.len()];
    let mut queue = Vec::new();
    for column in 0..LAYER {
        let mut light = FULL;
        for row in (0..rows).rev() {
            let index = row * LAYER + column;
            match cells.solidity[index] {
                Solidity::Solid => break,
                Solidity::Liquid => light = light.saturating_sub(1),
                Solidity::Empty => {}
            }
            level[index] = light;
            queue.push(index as u32);
        }
    }
    (level, queue)
}

/// Breadth first from the sky's cells: each open neighbor gets one level less, when that is more than it has.
fn spread_light(cells: &Cells, level: &mut [u8], mut queue: Vec<u32>) {
    let mut next = Vec::new();
    while !queue.is_empty() {
        for &index in &queue {
            spread_from(cells, level, index as usize, &mut next);
        }
        std::mem::swap(&mut queue, &mut next);
        next.clear();
    }
}

/// Gives each open neighbor of the cell at `index` one level less than it has, when that is more than the neighbor
/// has, and queues the ones that changed.
fn spread_from(cells: &Cells, level: &mut [u8], index: usize, next: &mut Vec<u32>) {
    let light = level[index];
    if light <= 1 {
        return;
    }
    for neighbor in neighbors(index, cells.padded_rows()) {
        if cells.solidity[neighbor] != Solidity::Solid && level[neighbor] < light - 1 {
            level[neighbor] = light - 1;
            next.push(neighbor as u32);
        }
    }
}

/// Marks every open cell connected to the sky's cells, however far.
fn flood_open(cells: &Cells, open: &mut [bool], mut stack: Vec<u32>) {
    while let Some(index) = stack.pop() {
        for neighbor in neighbors(index as usize, cells.padded_rows()) {
            if !open[neighbor] && cells.solidity[neighbor] != Solidity::Solid {
                open[neighbor] = true;
                stack.push(neighbor as u32);
            }
        }
    }
}

/// The up to six cells beside a padded index, inside the padded grid. A side with no cell is dropped by its
/// condition, so the wrapped index computed for it is never used.
pub(crate) fn neighbors(index: usize, rows: usize) -> impl Iterator<Item = usize> {
    let (x, z, row) = (index % SIDE, index / SIDE % SIDE, index / LAYER);
    [
        (x + 1 < SIDE).then_some(index.wrapping_add(1)),
        (x > 0).then_some(index.wrapping_sub(1)),
        (z + 1 < SIDE).then_some(index.wrapping_add(SIDE)),
        (z > 0).then_some(index.wrapping_sub(SIDE)),
        (row + 1 < rows).then_some(index.wrapping_add(LAYER)),
        (row > 0).then_some(index.wrapping_sub(LAYER)),
    ]
    .into_iter()
    .flatten()
}
