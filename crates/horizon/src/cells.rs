//! One tile's cells: the most solid block inside each cell, with one cell of the neighbors all
//! around (the padding), so faces at the tile's edges are hidden or shown as their neighbors say.

use crate::blocks::{BlockKey, BlockTable, FLOOR, Solidity};
use crate::columns::{Chunks, Run, Source, Standing};
use crate::shapes::Votes;
use crate::{TILE_CELLS, TileKey};

/// Cells along a padded side: the tile's 30 and one neighbor cell on each side.
pub(crate) const SIDE: usize = TILE_CELLS as usize + 2;
/// Cells in one padded horizontal layer.
pub(crate) const LAYER: usize = SIDE * SIDE;
/// The deepest inset a quad holds (10 bits); cells that coarse are too far away for it to show.
pub(crate) const MAX_INSET: i64 = 1023;

pub(crate) struct Cells {
    pub key: TileKey,
    /// Cell rows inside the world. Padded row 0 is below the world, padded row `rows + 1` above it.
    pub rows: usize,
    /// Block profiles by padded index `(row * SIDE + z) * SIDE + x`.
    pub blocks: Vec<BlockKey>,
    pub solidity: Vec<Solidity>,
    /// For a liquid cell, how far below its top the liquid's surface lies, in blocks: so every level's sea lies at
    /// sea level instead of at the top of its cells, and tiles of different levels meet without a step.
    pub insets: Vec<u16>,
    pub samples: usize,
    /// Largest observed within-cell disagreement, separate from conservative render bounds.
    pub detail_error: i32,
}

impl Cells {
    pub fn padded_rows(&self) -> usize {
        self.rows + 2
    }

    pub fn sample(source: &Source<'_>, table: &BlockTable, key: TileKey, samples: u32, surface_samples: u32) -> Option<Self> {
        let cell = key.cell();
        let rows = (i64::from(source.height) + cell - 1).div_euclid(cell) as usize;
        let mut blocks = vec![0u64; LAYER * (rows + 2)];
        let mut insets = vec![0u16; LAYER * (rows + 2)];
        blocks[..LAYER].fill(FLOOR);
        let sampling = Sampling::new(cell, samples, surface_samples);
        // Reading every column, a tile takes them exactly as the game's, so its trees match near terrain's at the
        // seam. Padding uses the same canonical chunk selection, including features crossing the tile's edges.
        let mut chunks = (sampling.step == 1).then(Chunks::default);
        let (west, north) = key.origin();
        let mut column = Column::new(rows, source.height);
        let mut count = 0;
        let mut detail_error = 0;
        for z in 0..SIDE {
            for x in 0..SIDE {
                let (cell_x, cell_z) = (west + (x as i64 - 1) * cell, north + (z as i64 - 1) * cell);
                count += column.read(source, table, (cell_x, cell_z), sampling, chunks.as_mut())?;
                column.write(table, cell, (x, z), &mut blocks, &mut insets);
                detail_error = detail_error.max(column.detail_error_at(x, z));
            }
        }
        let solidity = blocks.iter().map(|&number| table.get(number).solidity).collect();
        Some(Self { key, rows, blocks, solidity, insets, samples: count, detail_error })
    }
}

/// How a cell is read: its width in blocks, the samples along each side with the blocks between them, and the surface
/// samples along each side of a coarse cell (none when 0).
#[derive(Clone, Copy)]
struct Sampling {
    cell: i64,
    per_axis: i64,
    step: i64,
    surface: i64,
}

impl Sampling {
    /// At most `samples` by `samples` full columns per cell, and `surface_samples` by `surface_samples` surface columns
    /// when that is above 1 and the full samples leave blocks between them.
    fn new(cell: i64, samples: u32, surface_samples: u32) -> Self {
        let per_axis = i64::from(samples.max(1)).min(cell);
        let step = cell / per_axis;
        let surface = if step > 1 && surface_samples > 1 { i64::from(surface_samples).min(cell) } else { 0 };
        Self { cell, per_axis, step, surface }
    }

    /// Where full sample `index` of the cell at `origin` reads.
    fn sample_at(self, origin: (i64, i64), index: i64) -> (i64, i64) {
        spread(origin, index, self.per_axis, self.step, 0)
    }

    /// Where surface sample `index` of the cell at `origin` reads: not where a full sample does, unless by chance.
    fn surface_at(self, origin: (i64, i64), index: i64) -> (i64, i64) {
        spread(origin, index, self.surface, self.cell / self.surface, SURFACE_SALT)
    }

    /// Generator columns a cell reads.
    fn columns(self) -> usize {
        (self.per_axis * self.per_axis + self.surface * self.surface) as usize
    }
}

/// One column of cells being filled from samples: each cell keeps the most solid block seen, the highest on a tie,
/// and remembers how high that block reaches (`best`'s low 24 bits).
struct Column {
    numbers: Vec<BlockKey>,
    best: Vec<u32>,
    /// What the trees and rocks over a coarse cell vote.
    votes: Votes,
    surface_range: Option<(i32, i32)>,
}

impl Column {
    fn new(rows: usize, height: i32) -> Self {
        Self { numbers: vec![0; rows], best: vec![0; rows], votes: Votes::new(height), surface_range: None }
    }

    fn clear(&mut self) {
        self.numbers.fill(0);
        self.best.fill(0);
        self.surface_range = None;
    }

    /// Clears the column, then fills it from the samples of the cell at `origin`, then (a coarse cell) from its surface
    /// samples and the shapes of the trees and rocks over it. Returns how many columns it read, or `None` when the
    /// source gave up.
    fn read<'a>(&mut self, source: &Source<'a>, table: &BlockTable, origin: (i64, i64), sampling: Sampling, mut chunks: Option<&mut Chunks<'a>>) -> Option<usize> {
        self.clear();
        for index in 0..sampling.per_axis * sampling.per_axis {
            let (x, z) = sampling.sample_at(origin, index);
            let runs = if sampling.step == 1 { source.column(x, z, chunks.as_deref_mut()) } else { source.ground(x, z) }?;
            self.add(&runs, sampling.cell, source.height, table);
        }
        if sampling.step > 1 {
            self.add_surfaces(source, table, origin, sampling);
            self.add_shapes(source, table, origin, sampling)?;
            self.add_edits(source, table, origin, sampling.cell);
            self.probe_error(source, table, origin, sampling.cell);
        }
        Some(sampling.columns() + usize::from(sampling.step > 1) * 4)
    }

    fn detail_error(&self) -> i32 { self.surface_range.map_or(0, |(low, high)| high - low) }

    fn detail_error_at(&self, x: usize, z: usize) -> i32 {
        if (1..SIDE - 1).contains(&x) && (1..SIDE - 1).contains(&z) { self.detail_error() } else { 0 }
    }

    fn observe_height(&mut self, height: i32) {
        self.surface_range = Some(self.surface_range.map_or((height, height), |(low, high)| (low.min(height), high.max(height))));
    }

    /// Four independent cheap probes reveal steep shapes even when the configured full sample count is one.
    fn probe_error(&mut self, source: &Source<'_>, table: &BlockTable, (x, z): (i64, i64), cell: i64) {
        for (dx, dz) in [(0, 0), (cell - 1, 0), (0, cell - 1), (cell - 1, cell - 1)] {
            self.observe_runs(&source.surface(x + dx, z + dz), table);
        }
    }

    fn observe_runs(&mut self, runs: &[Run], table: &BlockTable) {
        let top = runs.iter().filter(|run| table.get(run.block).solidity != Solidity::Empty).map(|run| run.top).max();
        if let Some(height) = top { self.observe_height(height); }
    }

    /// Edits contribute even between normal probes; air removals still contribute their affected vertical extent.
    fn add_edits(&mut self, source: &Source<'_>, table: &BlockTable, origin: (i64, i64), cell: i64) {
        let edits = source.edited_runs((origin.0, origin.1, cell));
        if let (Some(low), Some(high)) = (edits.iter().map(|run| run.bottom).min(), edits.iter().map(|run| run.top).max()) {
            self.observe_height(low);
            self.observe_height(high);
        }
        self.add(&edits, cell, source.height, table);
    }

    /// Adds the top of the cell's surface samples, after its full samples so that theirs win a tie. A cell an edited
    /// section lies in has none: they would put back what the edit took away.
    fn add_surfaces(&mut self, source: &Source<'_>, table: &BlockTable, origin: (i64, i64), sampling: Sampling) {
        if sampling.surface == 0 || source.edited_within((origin.0, origin.1, sampling.cell)) {
            return;
        }
        for index in 0..sampling.surface * sampling.surface {
            let (x, z) = sampling.surface_at(origin, index);
            self.add(&source.surface(x, z), sampling.cell, source.height, table);
        }
    }

    /// Adds the real blocks of the trees and rocks over a cell up to `SHAPED_CELLS_MOST` wide: each standing on its own
    /// ground in a cell up to `OWN_GROUND_CELLS` wide, all on the first sample's ground in a wider one.
    fn add_shapes(&mut self, source: &Source<'_>, table: &BlockTable, origin: (i64, i64), sampling: Sampling) -> Option<()> {
        let cell = sampling.cell;
        if cell > SHAPED_CELLS_MOST {
            return Some(());
        }
        let standing = if cell <= OWN_GROUND_CELLS { Standing::OnOwnGround } else { Standing::OnSampleGround };
        let runs = source.shapes_over((origin.0, origin.1, cell), sampling.sample_at(origin, 0), standing, table, &mut self.votes)?;
        self.store(&runs, cell, source.height, table);
        Some(())
    }

    /// Adds runs to the cells, their tops counting in the cell's height variation (`detail_error`).
    fn add(&mut self, runs: &[Run], cell: i64, height: i32, table: &BlockTable) {
        self.observe_runs(runs, table);
        self.store(runs, cell, height, table);
    }

    /// Adds runs to the cells without counting their tops in the cell's height variation. Trees and rocks over a coarse
    /// cell draw as their crowns, but a finer tile would not draw the gaps between crowns much truer, so they must not
    /// make a forest's tiles finer: counted, every forest wanted the finest tiles out to several kilometers.
    fn store(&mut self, runs: &[Run], cell: i64, height: i32, table: &BlockTable) {
        if cell == 1 { self.add_canonical(runs, height, table); return; }
        self.add_coarse(runs, cell, height, table);
    }

    fn add_canonical(&mut self, runs: &[Run], height: i32, table: &BlockTable) {
        for run in runs {
            let solidity = table.get(run.block).solidity;
            for row in run.bottom.max(0)..run.top.min(height) {
                self.numbers[row as usize] = run.block;
                self.best[row as usize] = (solidity as u32) << 24 | (row + 1) as u32;
            }
        }
    }

    fn add_coarse(&mut self, runs: &[Run], cell: i64, height: i32, table: &BlockTable) {
        for run in runs {
            let solidity = table.get(run.block).solidity;
            let (bottom, top) = (i64::from(run.bottom.max(0)), i64::from(run.top.min(height)));
            if solidity == Solidity::Empty || bottom >= top {
                continue;
            }
            for row in bottom / cell..=(top - 1) / cell {
                let highest = top.min((row + 1) * cell);
                let rank = (solidity as u32) << 24 | highest as u32;
                let row = row as usize;
                if rank > self.best[row] {
                    self.best[row] = rank;
                    self.numbers[row] = run.block;
                }
            }
        }
    }

    /// Writes the column into the padded `blocks` at padded `(x, z)`, and a liquid cell's inset into `insets`.
    fn write(&self, table: &BlockTable, cell: i64, (x, z): (usize, usize), blocks: &mut [BlockKey], insets: &mut [u16]) {
        for (row, &number) in self.numbers.iter().enumerate() {
            let index = (row + 1) * LAYER + z * SIDE + x;
            blocks[index] = number;
            if table.get(number).solidity == Solidity::Liquid {
                let surface = i64::from(self.best[row] & 0xFF_FFFF);
                insets[index] = ((row as i64 + 1) * cell - surface).clamp(0, MAX_INSET) as u16;
            }
        }
    }
}

/// The widest cell that takes the shapes of the trees and rocks over it (level 5). A wider one holds so many tree spots
/// that drawing them costs more than the rest of the tile and grows with its area, for trees under a pixel wide: such
/// cells lie past 15 km, and at the default reach they are only the first coarse cover while finer tiles build.
const SHAPED_CELLS_MOST: i64 = 32;
/// The widest cell whose trees and rocks each stand on the ground of their own spot (level 3). In a wider one asking the
/// generator for every spot would cost more than the rest of the tile, so they stand on its first sample's ground.
const OWN_GROUND_CELLS: i64 = 8;
/// Keeps a surface sample from reading where a full sample of the same cell does.
const SURFACE_SALT: u64 = 0x2545_F491_4F6C_DD1D;

/// Where sample `index` of an `axis` by `axis` grid of squares `step` blocks wide, from `origin`, reads: `jitter` away
/// from its square's corner.
fn spread((x, z): (i64, i64), index: i64, axis: i64, step: i64, salt: u64) -> (i64, i64) {
    let (corner_x, corner_z) = (x + index % axis * step, z + index / axis * step);
    let (jitter_x, jitter_z) = jitter(corner_x, corner_z, step, salt);
    (corner_x + jitter_x, corner_z + jitter_z)
}

/// Where in its `step` by `step` square a sample reads: a fixed scatter by position, so regular patterns in the
/// world do not line up with the samples, and neighbor tiles read the same columns for their padding.
fn jitter(x: i64, z: i64, step: i64, salt: u64) -> (i64, i64) {
    if step <= 1 {
        return (0, 0);
    }
    let mut hash = (x as u64).wrapping_mul(0x9E37_79B9_7F4A_7C15) ^ (z as u64).wrapping_mul(0xC2B2_AE3D_27D4_EB4F) ^ salt;
    hash ^= hash >> 29;
    hash = hash.wrapping_mul(0xBF58_476D_1CE4_E5B9);
    hash ^= hash >> 32;
    ((hash % step as u64) as i64, ((hash >> 32) % step as u64) as i64)
}
