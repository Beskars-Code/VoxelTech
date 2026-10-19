//! The real shapes of trees and rocks in a coarse cell, as Voxy's mips downsample them: at each height the most common
//! block among the feature blocks inside the cell's square stands for the whole layer, so a canopy keeps its leaves
//! where the canopy is and a trunk its logs where the trunk is.

use worldgen::generate::{PlacedFeature, QueryWork};

use content::Facing;
use crate::blocks::{BlockKey, BlockTable, Solidity, block_key};
use crate::columns::Run;

/// How many blocks of each kind the features put at each height inside one cell. One `Votes` serves every cell of a tile:
/// `take_runs` empties it for the next.
pub(crate) struct Votes {
    /// By height: the kinds seen at it with their counts, in the order first seen.
    layers: Vec<Vec<(u16, u32)>>,
    /// The lowest and highest heights voted since the last `take_runs`; `low` above `high` when none.
    low: usize,
    high: usize,
}

impl Votes {
    pub fn new(height: i32) -> Self {
        Self { layers: vec![Vec::new(); height.max(0) as usize], low: usize::MAX, high: 0 }
    }

    /// Votes the blocks of `feature` inside the square from `(x0, z0)` that is `width` blocks wide. Air, plants and models
    /// never count, as in a cell.
    pub fn cast(&mut self, feature: &PlacedFeature, (x0, z0, width): (i64, i64, i64), table: &BlockTable, work: &QueryWork<'_>) -> Option<()> {
        feature.try_blocks(work, |x, y, z, number, _| {
            let inside = (0..width).contains(&(x - x0)) && (0..width).contains(&(z - z0));
            if inside && table.get(number).solidity != Solidity::Empty {
                self.vote(y, number);
            }
            Some(())
        })
    }

    /// The winning block of each height as runs of equal blocks; empties the votes.
    pub fn take_runs(&mut self) -> Vec<Run> {
        let mut runs: Vec<Run> = Vec::new();
        for y in self.low..=self.high.min(self.layers.len().saturating_sub(1)) {
            if let Some(number) = winner(&self.layers[y]) {
                extend(&mut runs, y as i32, number);
            }
            self.layers[y].clear();
        }
        (self.low, self.high) = (usize::MAX, 0);
        runs
    }

    fn vote(&mut self, y: i32, number: u16) {
        let Some(layer) = usize::try_from(y).ok().and_then(|y| self.layers.get_mut(y)) else { return };
        match layer.iter_mut().find(|(kind, _)| *kind == number) {
            Some((_, count)) => *count += 1,
            None => layer.push((number, 1)),
        }
        (self.low, self.high) = (self.low.min(y as usize), self.high.max(y as usize));
    }
}

/// The most common kind of a height's layer, the first seen on a tie.
fn winner(layer: &[(u16, u32)]) -> Option<u16> {
    layer.iter().rev().max_by_key(|&&(_, count)| count).map(|&(number, _)| number)
}

/// Adds the block `number` at height `y` to `runs`, joining it to the last run when it continues it.
fn extend(runs: &mut Vec<Run>, y: i32, number: u16) {
    let block: BlockKey = block_key(number, 0, Facing::Up);
    match runs.last_mut() {
        Some(last) if last.block == block && last.top == y => last.top += 1,
        _ => runs.push(Run { bottom: y, top: y + 1, block }),
    }
}
