//! Room between features. Each grid places its features on its own, so a rock
//! from one grid could stand in a tree from another. Where two would put blocks
//! in the same cell (leaves on leaves aside), the feature on the narrower grid,
//! the commoner one, gives way: a tree makes room for a rock, a giant tree or a
//! pool, and every feature for a vein's rock. A feature that gave way still keeps
//! its own room, so each one looks only at the grids wider than its own and stays
//! a pure function of the seed and its neighborhood (Rule 4).

use std::collections::{HashMap, HashSet};

use super::{Grid, Part, PlacedFeature, Site, try_feature_in_cell};
use crate::generate::QueryWork;

type Cell = (i64, i32, i64);

/// The cells one feature fills: all of them, and those not of leaves.
#[derive(Default)]
struct Taken {
    any: HashSet<Cell>,
    hard: HashSet<Cell>,
}

impl Taken {
    fn of(feature: &PlacedFeature, work: &QueryWork<'_>) -> Option<Self> {
        let mut taken = Self::default();
        feature.try_blocks(work, |x, y, z, _, part, _| {
            work.insert(&mut taken.any, (x, y, z))?;
            if part != Part::Soft {
                work.insert(&mut taken.hard, (x, y, z))?;
            }
            Some(())
        })?;
        Some(taken)
    }

    /// Whether `feature` puts a block in one of these cells, leaves on leaves aside.
    fn meets(&self, feature: &PlacedFeature, work: &QueryWork<'_>) -> Option<bool> {
        let mut meets = false;
        feature.try_blocks(work, |x, y, z, _, part, _| {
            meets = meets || if part == Part::Soft { self.hard.contains(&(x, y, z)) } else { self.any.contains(&(x, y, z)) };
            Some(())
        })?;
        Some(meets)
    }
}

/// A feature that stands first, with its cells drawn once it comes near another.
struct Rival<'s> {
    feature: Found<'s>,
    taken: Option<Taken>,
}

enum Found<'s> {
    Standing(&'s PlacedFeature),
    Placed(PlacedFeature),
}

impl Rival<'_> {
    fn feature(&self) -> &PlacedFeature {
        match &self.feature {
            Found::Standing(feature) => feature,
            Found::Placed(feature) => feature,
        }
    }

    fn crowds(&mut self, feature: &PlacedFeature, work: &QueryWork<'_>) -> Option<bool> {
        let rival = self.feature();
        let near = |a: i64, b: i64| (a - b).abs() <= rival.reach + feature.reach;
        if !near(rival.x, feature.x) || !near(rival.z, feature.z) { return Some(false); }
        if self.taken.is_none() { self.taken = Some(Taken::of(self.feature(), work)?); }
        self.taken.as_ref().expect("initialized occupancy").meets(feature, work)
    }
}

/// The features others make room for, found as they are needed: `standing`
/// ones (vein rocks), and those on the wider grids, one cell at a time.
pub(super) struct Rivals<'s> {
    standing: Vec<Rival<'s>>,
    cells: HashMap<(i64, i64, i64), Option<Rival<'s>>>,
}

impl<'s> Rivals<'s> {
    pub(super) fn new(standing: &'s [PlacedFeature], work: &QueryWork<'_>) -> Option<Self> {
        let mut rivals = work.capacity(standing.len())?;
        for feature in standing { work.step()?; rivals.push(Rival { feature: Found::Standing(feature), taken: None }); }
        Some(Self { standing: rivals, cells: HashMap::new() })
    }

    /// Whether `feature` must give way to a standing feature or one on a `wider` grid.
    pub(super) fn crowd<'a>(
        &mut self,
        feature: &PlacedFeature,
        wider: &[Grid],
        (seed, height): (u64, i32),
        site: &impl Fn(i64, i64) -> Option<Site<'a>>,
        work: &QueryWork<'_>,
    ) -> Option<bool> {
        for rival in &mut self.standing { work.step()?; if rival.crowds(feature, work)? { return Some(true); } }
        for &grid in wider {
            if self.crowd_grid(feature, grid, (seed, height), site, work)? { return Some(true); }
        }
        Some(false)
    }

    fn crowd_grid<'a>(&mut self, feature: &PlacedFeature, Grid { spacing, reach, .. }: Grid, (seed, height): (u64, i32), site: &impl Fn(i64, i64) -> Option<Site<'a>>, work: &QueryWork<'_>) -> Option<bool> {
        let cells = |at: i64| (at - feature.reach - reach).div_euclid(spacing)..=(at + feature.reach + reach).div_euclid(spacing);
        for cell_z in cells(feature.z) {
            for cell_x in cells(feature.x) {
                work.step()?;
                let rival = self.rival((spacing, cell_x, cell_z), (seed, height), site, work)?;
                let Some(rival) = rival else { continue; };
                if rival.crowds(feature, work)? { return Some(true); }
            }
        }
        Some(false)
    }

    fn rival<'a>(&mut self, key: (i64, i64, i64), (seed, height): (u64, i32), site: &impl Fn(i64, i64) -> Option<Site<'a>>, work: &QueryWork<'_>) -> Option<&mut Option<Rival<'s>>> {
        if !self.cells.contains_key(&key) {
            work.map_room(&mut self.cells)?;
            let placed = try_feature_in_cell(seed, height, key.0, (key.1, key.2), site, work)?;
            self.cells.insert(key, placed.map(|placed| Rival { feature: Found::Placed(placed), taken: None }));
        }
        self.cells.get_mut(&key)
    }
}
