//! Room between features. Each grid places its features on its own, so a rock
//! from one grid could stand in a tree from another. Where two would put blocks
//! in the same cell (leaves on leaves aside), the feature on the narrower grid,
//! the commoner one, gives way: a tree makes room for a rock, a giant tree or a
//! pool, and every feature for a vein's rock. A feature that gave way still keeps
//! its own room, so each one looks only at the grids wider than its own and stays
//! a pure function of the seed and its neighborhood (Rule 4).

use std::cell::OnceCell;
use std::collections::{HashMap, HashSet};

use super::{Grid, Part, PlacedFeature, Site, feature_in_cell};

type Cell = (i64, i32, i64);

/// The cells one feature fills: all of them, and those not of leaves.
#[derive(Default)]
struct Taken {
    any: HashSet<Cell>,
    hard: HashSet<Cell>,
}

impl Taken {
    fn of(feature: &PlacedFeature) -> Self {
        let mut taken = Self::default();
        feature.blocks(|x, y, z, _, part| {
            taken.any.insert((x, y, z));
            if part != Part::Soft {
                taken.hard.insert((x, y, z));
            }
        });
        taken
    }

    /// Whether `feature` puts a block in one of these cells, leaves on leaves aside.
    fn meets(&self, feature: &PlacedFeature) -> bool {
        let mut meets = false;
        feature.blocks(|x, y, z, _, part| {
            meets = meets || if part == Part::Soft { self.hard.contains(&(x, y, z)) } else { self.any.contains(&(x, y, z)) };
        });
        meets
    }
}

/// A feature that stands first, with its cells drawn once it comes near another.
struct Rival<'s> {
    feature: Found<'s>,
    taken: OnceCell<Taken>,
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

    fn crowds(&self, feature: &PlacedFeature) -> bool {
        let rival = self.feature();
        let near = |a: i64, b: i64| (a - b).abs() <= rival.reach + feature.reach;
        near(rival.x, feature.x) && near(rival.z, feature.z) && self.taken.get_or_init(|| Taken::of(rival)).meets(feature)
    }
}

/// The features others make room for, found as they are needed: `standing`
/// ones (vein rocks), and those on the wider grids, one cell at a time.
pub(super) struct Rivals<'s> {
    standing: Vec<Rival<'s>>,
    cells: HashMap<(i64, i64, i64), Option<Rival<'s>>>,
}

impl<'s> Rivals<'s> {
    pub(super) fn new(standing: &'s [PlacedFeature]) -> Self {
        let standing = standing.iter().map(|feature| Rival { feature: Found::Standing(feature), taken: OnceCell::new() }).collect();
        Self { standing, cells: HashMap::new() }
    }

    /// Whether `feature` must give way to a standing feature or one on a `wider` grid.
    pub(super) fn crowd<'a>(
        &mut self,
        feature: &PlacedFeature,
        wider: &[Grid],
        (seed, height): (u64, i32),
        site: &impl Fn(i64, i64) -> Option<Site<'a>>,
    ) -> bool {
        if self.standing.iter().any(|rival| rival.crowds(feature)) {
            return true;
        }
        for &Grid { spacing, reach } in wider {
            let cells = |at: i64| (at - feature.reach - reach).div_euclid(spacing)..=(at + feature.reach + reach).div_euclid(spacing);
            for cell_z in cells(feature.z) {
                for cell_x in cells(feature.x) {
                    let rival = self.cells.entry((spacing, cell_x, cell_z)).or_insert_with(|| {
                        feature_in_cell(seed, height, spacing, (cell_x, cell_z), site).map(|placed| Rival { feature: Found::Placed(placed), taken: OnceCell::new() })
                    });
                    if rival.as_ref().is_some_and(|rival| rival.crowds(feature)) {
                        return true;
                    }
                }
            }
        }
        false
    }
}
