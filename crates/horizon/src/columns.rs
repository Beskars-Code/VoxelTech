//! The world generator's block columns, with the sections players edited laid over them.

use std::cell::RefCell;
use std::collections::HashMap;

use content::Facing;
use worldgen::generate::{BlockRun, ChunkColumns, PlacedFeature, QueryWork, Site, Surface, WorldPlan};

use crate::EditedSection;
use crate::blocks::{BlockKey, BlockTable, block_key};
use crate::shapes::Votes;

const SECTION: i64 = 15;
/// What one column query may use: far beyond any real column, so only cancelling stops one.
const QUERY_BYTES: usize = 64 << 20;
const QUERY_STEPS: u64 = 1 << 40;
const MAX_RUNS: usize = 4096;

/// One block over the heights `bottom..top`.
#[derive(Clone, Copy)]
pub(crate) struct Run {
    pub bottom: i32,
    pub top: i32,
    pub block: BlockKey,
}

impl From<BlockRun> for Run {
    fn from(BlockRun { bottom, top, number, part, facing }: BlockRun) -> Self {
        Self { bottom, top, block: block_key(number, part, facing) }
    }
}

pub(crate) struct Source<'a> {
    plan: &'a WorldPlan,
    edits: HashMap<(i32, i32), Vec<&'a EditedSection<'a>>>,
    half_size: i64,
    pub height: i32,
    pub cancelled: &'a dyn Fn() -> bool,
    /// Where features stand, by the spot of the feature: each spot is read from the generator once for the whole tile.
    sites: RefCell<HashMap<(i64, i64), Option<Site<'a>>>>,
}

/// Where the features over a coarse cell stand.
#[derive(Clone, Copy)]
pub(crate) enum Standing {
    /// Each on the ground of its own spot, as stored generation puts it: for cells narrow enough to tell.
    OnOwnGround,
    /// All on the ground of the cell's first sample, and none where that is a landform.
    OnSampleGround,
}

/// The chunks a tile has asked for so far, each with its trees and rocks chosen once.
#[derive(Default)]
pub(crate) struct Chunks<'a> {
    chunks: HashMap<(i32, i32), Option<ChunkColumns<'a>>>,
}

impl<'a> Source<'a> {
    pub fn new(plan: &'a WorldPlan, edits: &'a [EditedSection<'a>], half_size: i64, height: i32, cancelled: &'a dyn Fn() -> bool) -> Self {
        let mut by_chunk: HashMap<(i32, i32), Vec<&EditedSection>> = HashMap::new();
        for section in edits {
            by_chunk.entry((section.chunk_x, section.chunk_z)).or_default().push(section);
        }
        Self { plan, edits: by_chunk, half_size, height, cancelled, sites: RefCell::default() }
    }

    /// The column at block `(x, z)` from the bottom of the world up, air included; all air outside the world.
    /// With `chunks`, exactly as the game's: the chunk's trees and rocks are chosen once for all its columns, worth
    /// it when a tile reads every column. Without, a column read on its own, whose trees stand on its own ground.
    /// Cached chunks use full-depth canonical generation, including caves, ores and feature parts.
    pub fn column(&self, x: i64, z: i64, chunks: Option<&mut Chunks<'a>>) -> Option<Vec<Run>> {
        self.edited_over((x, z), |chunk| self.generated((x, z), chunk, chunks))
    }

    /// Like `column` without trees and rocks, for a coarse cell's samples: the cell's own features come from `shapes_over`.
    pub fn ground(&self, x: i64, z: i64) -> Option<Vec<Run>> {
        self.edited_over((x, z), |_| Some(self.plan.try_ground_runs(x, z, MAX_RUNS, &self.query_work())?.into_iter().map(Run::from).collect()))
    }

    /// The top of the column at `(x, z)` for a surface sample: its highest block from the bottom of the world up to its
    /// top, then its water; nothing outside the world. Generated, so a cell with an edited section does not read it.
    pub fn surface(&self, x: i64, z: i64) -> Vec<Run> {
        if self.outside_world(x, z) {
            return Vec::new();
        }
        let Surface { ground, fluid } = self.plan.surface_at(x, z);
        std::iter::once(ground).chain(fluid.into_iter().flatten()).map(Run::from).collect()
    }

    /// The real blocks of the trees and rocks whose blocks can fall in a coarse cell, the square from `(x0, z0)` that is
    /// `width` blocks wide: at each height the most common block among them, as runs (`Votes`). The features are generated,
    /// so none where an edited section lies in the cell (its blocks win), and none outside the world.
    pub fn shapes_over(&self, square: (i64, i64, i64), sample: (i64, i64), standing: Standing, table: &BlockTable, votes: &mut Votes) -> Option<Vec<Run>> {
        if self.outside_world(sample.0, sample.1) || self.edited_within(square) {
            return Some(Vec::new());
        }
        let work = self.query_work();
        for feature in &self.features_over(square, sample, standing, &work)? {
            votes.cast(feature, square, table, &work)?;
        }
        Some(votes.take_runs())
    }

    fn features_over(&self, square: (i64, i64, i64), sample: (i64, i64), standing: Standing, work: &QueryWork<'_>) -> Option<Vec<PlacedFeature>> {
        match standing {
            Standing::OnOwnGround => self.plan.try_features_over(square, |x, z| self.site(x, z), work),
            Standing::OnSampleGround => {
                let Some(site) = self.plan.sample_site(sample.0, sample.1) else { return Some(Vec::new()) };
                self.plan.try_features_over(square, |_, _| Some(site), work)
            }
        }
    }

    /// Where a feature spotted at `(x, z)` may stand, asked of the generator once per tile.
    fn site(&self, x: i64, z: i64) -> Option<Site<'a>> {
        *self.sites.borrow_mut().entry((x, z)).or_insert_with(|| self.plan.feature_site(x, z))
    }

    /// Whether an edited section lies in a chunk the square from `(x0, z0)` that is `width` blocks wide touches.
    pub fn edited_within(&self, (x0, z0, width): (i64, i64, i64)) -> bool {
        let chunks = |from: i64| from.div_euclid(SECTION)..=(from + width - 1).div_euclid(SECTION);
        let (across, down) = (chunks(x0), chunks(z0));
        self.edits.keys().any(|&(chunk_x, chunk_z)| across.contains(&i64::from(chunk_x)) && down.contains(&i64::from(chunk_z)))
    }

    pub fn edited_runs(&self, square: (i64, i64, i64)) -> Vec<Run> {
        let mut runs = Vec::new();
        let mut sections: Vec<_> = self.edits.values().flatten().copied().collect();
        sections.sort_unstable_by_key(|section| (section.chunk_x, section.chunk_z, section.level));
        for section in sections {
            runs.extend(section.blocks.iter().enumerate().filter_map(|(index, _)| edited_run(section, index, square, self.height)));
        }
        runs
    }

    fn outside_world(&self, x: i64, z: i64) -> bool {
        x < -self.half_size || x >= self.half_size || z < -self.half_size || z >= self.half_size
    }

    /// The column at `(x, z)` as `generate` gives it for the column's chunk, with the edited sections of that chunk laid over it;
    /// all air outside the world.
    fn edited_over(&self, (x, z): (i64, i64), generate: impl FnOnce((i32, i32)) -> Option<Vec<Run>>) -> Option<Vec<Run>> {
        if self.outside_world(x, z) {
            return Some(Vec::new());
        }
        let chunk = (x.div_euclid(SECTION) as i32, z.div_euclid(SECTION) as i32);
        let runs = generate(chunk)?;
        Some(match self.edits.get(&chunk) {
            Some(sections) => self.edited(runs, sections, x.rem_euclid(SECTION) as usize, z.rem_euclid(SECTION) as usize),
            None => runs,
        })
    }

    /// The generator's runs for the column at `(x, z)` in `chunk`, read through `chunks` when given.
    fn generated(&self, (x, z): (i64, i64), chunk: (i32, i32), chunks: Option<&mut Chunks<'a>>) -> Option<Vec<Run>> {
        let work = self.query_work();
        let generated = match chunks {
            Some(chunks) => {
                let columns = chunks.chunks.entry(chunk).or_insert_with(|| self.plan.try_chunk_columns(chunk.0, chunk.1, &work));
                let line = (x.rem_euclid(SECTION) + SECTION * z.rem_euclid(SECTION)) as usize;
                columns.as_ref()?.try_column_runs(line, MAX_RUNS, &work)?
            }
            None => self.plan.try_coarse_column_runs(x, z, MAX_RUNS, &work)?,
        };
        Some(generated.into_iter().map(Run::from).collect())
    }

    fn query_work(&self) -> QueryWork<'a> {
        QueryWork::new(QUERY_BYTES, QUERY_STEPS, self.cancelled)
    }

    /// Lays the edited sections of a column's chunk over its generated runs.
    fn edited(&self, runs: Vec<Run>, sections: &[&EditedSection], x: usize, z: usize) -> Vec<Run> {
        let mut blocks = vec![0; self.height.max(0) as usize];
        fill_runs(&mut blocks, runs, self.height);
        fill_sections(&mut blocks, sections, x, z);
        runs_of(blocks)
    }
}

/// Writes each run's block over the heights it covers, inside the world.
fn fill_runs(blocks: &mut [BlockKey], runs: Vec<Run>, height: i32) {
    for run in runs {
        for y in run.bottom.max(0)..run.top.min(height) {
            blocks[y as usize] = run.block;
        }
    }
}

/// Writes the blocks of the edited sections at the column `(x, z)` over `blocks`, where they are inside the world.
fn fill_sections(blocks: &mut [BlockKey], sections: &[&EditedSection], x: usize, z: usize) {
    for section in sections {
        for y in 0..SECTION as usize {
            let at = section.level as usize * SECTION as usize + y;
            if at < blocks.len() {
                blocks[at] = edited_block(section, x + SECTION as usize * (z + SECTION as usize * y));
            }
        }
    }
}

/// The blocks of a column from the bottom up, joined into runs of equal blocks.
fn runs_of(blocks: Vec<BlockKey>) -> Vec<Run> {
    let mut result: Vec<Run> = Vec::new();
    for (y, block) in blocks.into_iter().enumerate() {
        match result.last_mut() {
            Some(last) if last.block == block => last.top += 1,
            _ => result.push(Run { bottom: y as i32, top: y as i32 + 1, block }),
        }
    }
    result
}

fn edited_block(section: &EditedSection<'_>, index: usize) -> BlockKey {
    let facing = section.facings.get(index).copied().and_then(Facing::from_number).unwrap_or(Facing::Up);
    block_key(section.blocks[index], section.parts.get(index).copied().unwrap_or(0), facing)
}

fn edited_run(section: &EditedSection<'_>, index: usize, (x0, z0, width): (i64, i64, i64), height: i32) -> Option<Run> {
    let side = SECTION as usize;
    let x = i64::from(section.chunk_x) * SECTION + (index % side) as i64;
    let z = i64::from(section.chunk_z) * SECTION + (index / side % side) as i64;
    let y = section.level * SECTION as i32 + (index / (side * side)) as i32;
    if !(x0..x0 + width).contains(&x) || !(z0..z0 + width).contains(&z) || !(0..height).contains(&y) { return None; }
    Some(Run { bottom: y, top: y + 1, block: edited_block(section, index) })
}
