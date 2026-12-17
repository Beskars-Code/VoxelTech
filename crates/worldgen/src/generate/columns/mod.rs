//! Complete generated block columns, shared by stored sections and bounded run queries.

mod far;

pub use far::Surface;

use super::veins::PlacedVein;
use super::{AIR, Column, Part, PlacedFeature, QueryWork, SIDE, Site, WorldPlan, chunk_of, origin};
use content::Facing;

/// One palette number and part over a half-open interval of world heights, including air (number 0).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BlockRun { pub bottom: i32, pub top: i32, pub number: u16, pub part: u16, pub facing: Facing }

pub(super) struct Composed {
    pub blocks: Vec<u16>,
    pub parts: Vec<(usize, u16)>,
    pub facings: Vec<Facing>,
}

struct GrownPlant { number: u16, cells: Vec<usize> }

/// What every column of one ground area shares: its width in blocks, how far under the surface caves and ores are
/// carved (all the way down when `None`), and the vein over its chunk.
struct GroundFill<'a> {
    side: usize,
    cave_depth: Option<i32>,
    vein: Option<PlacedVein<'a>>,
}

impl GroundFill<'_> {
    /// How many blocks the area holds: `side` by `side` columns as high as the world; `None` when that overflows.
    fn volume(&self, height: i32) -> Option<usize> {
        self.side.checked_mul(self.side)?.checked_mul(height as usize)
    }
}

/// A native footprint's selected features. Keep its query work context alive until it is dropped.
pub struct ChunkColumns<'a> {
    plan: &'a WorldPlan,
    origin: (i64, i64),
    features: Vec<PlacedFeature>,
}

impl ChunkColumns<'_> {
    /// X-fast index in 0..225. Uses the same work allowance as feature selection.
    pub fn try_column_runs(&self, line: usize, max_runs: usize, work: &QueryWork<'_>) -> Option<Vec<BlockRun>> {
        if line >= SIDE * SIDE { return None; }
        let at = (self.origin.0 + (line % SIDE) as i64, self.origin.1 + (line / SIDE) as i64);
        let Composed { blocks, parts, facings } = self.plan.compose_selected(at, 1, &self.features, None, work)?;
        runs_for_column(&blocks, &part_cells(blocks.len(), &parts, work)?, &facings, 1, 0, max_runs, work)
    }
}

impl WorldPlan {
    pub fn try_column_runs(&self, x: i64, z: i64, max_runs: usize, work: &QueryWork<'_>) -> Option<Vec<BlockRun>> {
        let features = self.try_features_near(x, z, 1, work)?;
        let Composed { blocks, parts, facings } = self.compose_selected((x, z), 1, &features, None, work)?;
        runs_for_column(&blocks, &part_cells(blocks.len(), &parts, work)?, &facings, 1, 0, max_runs, work)
    }

    pub fn try_chunk_columns(&self, chunk_x: i32, chunk_z: i32, work: &QueryWork<'_>) -> Option<ChunkColumns<'_>> {
        let at = origin(chunk_x, chunk_z);
        let features = self.try_features_near(at.0, at.1, SIDE as i64, work)?;
        Some(ChunkColumns { plan: self, origin: at, features })
    }

    pub(super) fn compose_columns(&self, at: (i64, i64), side: usize) -> Composed {
        let work = QueryWork::unlimited();
        let features = self.try_features_near(at.0, at.1, side as i64, &work).expect("unlimited features");
        self.compose_selected(at, side, &features, None, &work).expect("unlimited composition")
    }

    /// `cave_depth`: how far under each column's surface caves and ores are carved; all the way down when `None`.
    fn compose_selected(&self, at: (i64, i64), side: usize, features: &[PlacedFeature], cave_depth: Option<i32>, work: &QueryWork<'_>) -> Option<Composed> {
        let (blocks, plants) = self.ground(at, side, cave_depth, work)?;
        let facings = work.filled(blocks.len(), Facing::Up)?;
        let mut cells = Composed { blocks, parts: Vec::new(), facings };
        self.add_features(at, side, features, &mut cells, work)?;
        cells.parts = whole_plants(&mut cells.blocks, &plants, work)?;
        Some(cells)
    }

    fn ground(&self, (x0, z0): (i64, i64), side: usize, cave_depth: Option<i32>, work: &QueryWork<'_>) -> Option<(Vec<u16>, Vec<GrownPlant>)> {
        let (chunk_x, chunk_z) = chunk_of(x0, z0);
        let fill = GroundFill { side, cave_depth, vein: self.veins.vein_for_chunk(self.seed, chunk_x, chunk_z) };
        let mut blocks = work.filled(fill.volume(self.height)?, AIR)?;
        let mut plants = Vec::new();
        for local_z in 0..side {
            for local_x in 0..side {
                self.ground_column(&fill, (x0 + local_x as i64, z0 + local_z as i64), (local_x, local_z), &mut blocks, &mut plants, work)?;
            }
        }
        Some((blocks, plants))
    }

    /// One column of the ground at `(x, z)`, local `(local_x, local_z)` in the area: its blocks, then the plant it grows.
    fn ground_column(&self, fill: &GroundFill, at: (i64, i64), local: (usize, usize), blocks: &mut [u16], plants: &mut Vec<GrownPlant>, work: &QueryWork<'_>) -> Option<()> {
        work.step()?;
        let column = self.column(at.0, at.1);
        self.carve_column(fill, &column, at, local, blocks, work)?;
        if let Some(plant) = self.grow_cover(&column, at, local, fill.side, blocks, work)? { work.push(plants, plant)?; }
        Some(())
    }

    /// The ground blocks of a column, from the bottom up to the highest of its ground and water.
    fn carve_column(&self, fill: &GroundFill, column: &Column, (x, z): (i64, i64), (local_x, local_z): (usize, usize), blocks: &mut [u16], work: &QueryWork<'_>) -> Option<()> {
        let carved_from = fill.cave_depth.map_or(i32::MIN, |depth| column.top - depth);
        for y in 0..=column.visible_top().min(self.height - 1) {
            work.step()?;
            blocks[index(fill.side, local_x, y as usize, local_z)] = self.ground_block(fill, column, carved_from, (x, y, z));
        }
        Some(())
    }

    /// The block at `(x, y, z)` in a column: its ground, with ore from the chunk's vein; below `carved_from` no caves or ores.
    fn ground_block(&self, fill: &GroundFill, column: &Column, carved_from: i32, (x, y, z): (i64, i32, i64)) -> u16 {
        if y < carved_from {
            self.block_with_ore(column, x, y, z, false, || self.terrain.stone)
        } else {
            self.block_with_ore(column, x, y, z, true, || {
                fill.vein.as_ref().and_then(|vein| vein.ore_at(self.seed, x, y, z)).unwrap_or(self.terrain.stone)
            })
        }
    }

    fn grow_cover(&self, column: &Column, (x, z): (i64, i64), (local_x, local_z): (usize, usize), side: usize, blocks: &mut [u16], work: &QueryWork<'_>) -> Option<Option<GrownPlant>> {
        let Some((base, stack)) = self.try_ground_cover(column, x, z, work)? else { return Some(None); };
        if stack.whole && base + stack.blocks.len() as i32 > self.height { return Some(None); }
        let count = stack.blocks.len().min((self.height - base).max(0) as usize);
        let mut cells = work.capacity(count)?;
        for y in (base..self.height).take(stack.blocks.len()) { work.step()?; cells.push(index(side, local_x, y as usize, local_z)); }
        for (&at, &plant) in cells.iter().zip(&stack.blocks) { work.step()?; blocks[at] = plant; }
        Some(stack.whole.then(|| GrownPlant { number: stack.blocks[0], cells }))
    }

    /// Carving, then soft, then solid blocks, in the same order for every query.
    fn add_features(&self, (x0, z0): (i64, i64), side: usize, features: &[PlacedFeature], cells: &mut Composed, work: &QueryWork<'_>) -> Option<()> {
        // A feature whose reach misses the area puts no block in it: skipping it changes nothing but the time.
        let reaching: Vec<&PlacedFeature> = features.iter().filter(|feature| feature.reaches((x0, z0), side as i64)).collect();
        for pass in Part::ORDER {
            for feature in &reaching {
                work.step()?;
                feature.try_blocks(work, |x, y, z, block, part, facing| {
                    if part == pass { self.put_feature_block(cells, (x - x0, y, z - z0), side, block, part, facing); }
                    Some(())
                })?;
            }
        }
        Some(())
    }

    fn put_feature_block(&self, cells: &mut Composed, (local_x, y, local_z): (i64, i32, i64), side: usize, block: u16, part: Part, facing: Facing) {
        let inside = |local: i64| (0..side as i64).contains(&local);
        if !inside(local_x) || !inside(local_z) || !(0..self.height).contains(&y) { return; }
        let index = index(side, local_x as usize, y as usize, local_z as usize);
        if part.writes_over(cells.blocks[index]) {
            cells.blocks[index] = block;
            cells.facings[index] = facing;
        }
    }
}

fn whole_plants(blocks: &mut [u16], plants: &[GrownPlant], work: &QueryWork<'_>) -> Option<Vec<(usize, u16)>> {
    let mut parts = Vec::new();
    for plant in plants {
        work.step()?;
        if survives(blocks, plant, work)? {
            for (part, &at) in plant.cells.iter().enumerate().skip(1) { work.step()?; work.push(&mut parts, (at, part as u16))?; }
            continue;
        }
        for &at in &plant.cells { work.step()?; if blocks[at] == plant.number { blocks[at] = AIR; } }
    }
    Some(parts)
}

fn survives(blocks: &[u16], plant: &GrownPlant, work: &QueryWork<'_>) -> Option<bool> {
    for &at in &plant.cells { work.step()?; if blocks[at] != plant.number { return Some(false); } }
    Some(true)
}

fn part_cells(count: usize, parts: &[(usize, u16)], work: &QueryWork<'_>) -> Option<Vec<u16>> {
    let mut cells = work.filled(count, 0)?;
    for &(cell, part) in parts { work.step()?; cells[cell] = part; }
    Some(cells)
}

fn runs_for_column(blocks: &[u16], parts: &[u16], facings: &[Facing], side: usize, line: usize, max_runs: usize, work: &QueryWork<'_>) -> Option<Vec<BlockRun>> {
    let mut runs: Vec<BlockRun> = Vec::new();
    for (y, layer) in blocks.chunks_exact(side * side).enumerate() {
        work.step()?;
        let (number, part, facing) = (layer[line], parts[line + y * side * side], facings[line + y * side * side]);
        if let Some(previous) = runs.last_mut().filter(|previous| previous.number == number && previous.part == part && previous.facing == facing) { previous.top = (y + 1) as i32; continue; }
        if runs.len() == max_runs { return None; }
        work.push(&mut runs, BlockRun { bottom: y as i32, top: (y + 1) as i32, number, part, facing })?;
    }
    Some(runs)
}

fn index(side: usize, local_x: usize, y: usize, local_z: usize) -> usize { local_x + side * (local_z + side * y) }
