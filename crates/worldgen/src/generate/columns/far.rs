//! Columns for far terrain, cheaper than stored ones where nobody can tell: caves and ores are
//! carved only near the surface (deeper, they show only from inside). A coarse cell reads its samples as
//! ground only (`try_ground_runs`) and takes the real blocks of the trees and rocks over it, from the
//! features that `try_features_over` finds; its surface samples read just a column's top (`surface_at`).

use super::{BlockRun, ChunkColumns, PlacedFeature, QueryWork, Site, WorldPlan, part_cells, runs_for_column};

/// Blocks under a column's surface below which far terrain carves no caves or ores.
pub const FAR_CAVE_DEPTH: i32 = 24;

/// What a surface sample reads of a column: its highest ground block filling down from its top, and the water over it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Surface {
    /// The highest ground block over the heights `0..=top`.
    pub ground: BlockRun,
    /// Fluid body and, when different, its frozen surface. Runs never overlap.
    pub fluid: [Option<BlockRun>; 2],
}

impl ChunkColumns<'_> {
    /// Like `try_column_runs`, with caves and ores only within `FAR_CAVE_DEPTH` of the surface: far terrain's
    /// finest cells, whose trees stand exactly where the game's do.
    pub fn try_far_column_runs(&self, line: usize, max_runs: usize, work: &QueryWork<'_>) -> Option<Vec<BlockRun>> {
        if line >= super::SIDE * super::SIDE { return None; }
        let at = (self.origin.0 + (line % super::SIDE) as i64, self.origin.1 + (line / super::SIDE) as i64);
        let super::Composed { blocks, parts, facings } = self.plan.compose_selected(at, 1, &self.features, Some(FAR_CAVE_DEPTH), work)?;
        runs_for_column(&blocks, &part_cells(blocks.len(), &parts, work)?, &facings, 1, 0, max_runs, work)
    }
}

impl WorldPlan {
    /// One column read on its own, for the padding around a tile of whole columns: caves and ores only within
    /// `FAR_CAVE_DEPTH` of the surface, and the trees and rocks of the feature cells around it standing on its own
    /// ground, none giving way to another.
    pub fn try_coarse_column_runs(&self, x: i64, z: i64, max_runs: usize, work: &QueryWork<'_>) -> Option<Vec<BlockRun>> {
        let site = self.site_on(&self.column(x, z));
        let features = self.try_features_over((x, z, 1), |_, _| site, work)?;
        self.coarse_runs((x, z), &features, max_runs, work)
    }

    /// One column of ground for a coarse cell's sample: as `try_coarse_column_runs`, without trees and rocks.
    pub fn try_ground_runs(&self, x: i64, z: i64, max_runs: usize, work: &QueryWork<'_>) -> Option<Vec<BlockRun>> {
        self.coarse_runs((x, z), &[], max_runs, work)
    }

    /// Every tree and rock whose blocks can fall in the square from `(x0, z0)` that is `width` blocks wide, each
    /// standing where `site` says, none giving way to another.
    pub fn try_features_over<'a>(&'a self, square: (i64, i64, i64), site: impl Fn(i64, i64) -> Option<Site<'a>>, work: &QueryWork<'_>) -> Option<Vec<PlacedFeature>> {
        self.features.try_features_reaching(self.seed, self.height, square, site, work)
    }

    /// Where every feature of a wide cell stands, on the ground of the cell's sample at `(x, z)`: nowhere on a landform
    /// (spires, mesas, canyons), whose ground says little about the trees around it.
    pub fn sample_site(&self, x: i64, z: i64) -> Option<Site<'_>> {
        let column = self.column(x, z);
        self.site_on(&column).filter(|_| column.landform.is_none())
    }

    /// The top of the column at `(x, z)`, read without its caves, ores and features: one `column` and two blocks, a third of
    /// what a far column costs.
    pub fn surface_at(&self, x: i64, z: i64) -> Surface {
        let column = self.column(x, z);
        let block = |y: i32| self.block_at(&column, x, y, z);
        let ground = BlockRun { bottom: 0, top: column.top + 1, number: block(column.top), part: 0, facing: content::Facing::Up };
        let fluid = column.fluid.map_or([None; 2], |fluid| fluid.runs(column.top + 1));
        Surface { ground, fluid }
    }

    /// The column at `at` composed from the `features` (those not reaching it change nothing).
    fn coarse_runs(&self, at: (i64, i64), features: &[PlacedFeature], max_runs: usize, work: &QueryWork<'_>) -> Option<Vec<BlockRun>> {
        let super::Composed { blocks, parts, facings } = self.compose_selected(at, 1, features, Some(FAR_CAVE_DEPTH), work)?;
        runs_for_column(&blocks, &part_cells(blocks.len(), &parts, work)?, &facings, 1, 0, max_runs, work)
    }
}
