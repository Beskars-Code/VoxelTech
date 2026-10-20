//! Rivers and lakes on two levels. Once per world, a coarse grid of the terrain
//! (cells 256 blocks wide, so it stays small as the world grows) is flooded
//! inward from the sea (priority flood), so every cell drains downhill to the
//! sea, and cells in a closed basin fill up to where it spills over. Only deep
//! basins keep their water as lakes; a river cuts through the rim of a
//! shallower one, so its water never stands above the ground. Flow adds up
//! downstream, and a cell with enough flow carries a river to the cell it
//! drains into. Near a river, each chunk works out the river's course itself:
//! the straight stretch between two cells, split into bends rolled from the
//! seed and that pair of cells. The map comes from the seed alone, so it is
//! the same every time; every chunk reads it and none waits for another (Rule 4).

use std::cmp::Reverse;
use std::collections::{BinaryHeap, HashMap};

use rayon::prelude::*;

mod falls;

use falls::{Fall, RiverSurface};
use super::fluids::{FluidMaterial, FluidSurface};

use super::noise::{fractal_2d, smoothstep};
use super::random::roll;

/// Blocks along each side of a drainage cell.
pub const CELL_BLOCKS: f64 = 256.0;
/// Cells that drain through a cell before it carries a river: the land of a square about 800 blocks wide.
const RIVER_FLOW: f32 = 10.0;
/// How deep a basin must be (in blocks, at a cell's center) to hold a lake.
const LAKE_DEPTH: f32 = 14.0;
/// Distance from a lake cell's center (in blocks) to the crest of the bank that closes the lake,
/// and how fast the bank's sides fall away from that crest (blocks down per block across).
const LAKE_REACH: f64 = 200.0;
const BANK_SLOPE: f64 = 0.2;
/// How far rivers wiggle off their course, in blocks.
const MEANDER: f64 = 22.0;
/// How far lake shores wander off their round shape, in blocks.
const SHORE_WANDER: f64 = 90.0;
/// A river's course between two cells is split in halves this many times...
const SPLITS: u32 = 2;
const PIECES: usize = 1 << SPLITS;
/// ...and each new bend moves sideways by up to this share of the stretch it splits.
const BEND: f64 = 0.22;
/// Rivers owned by cells this many cells around a column are checked: enough for the widest bend and bank.
const RIVER_SEARCH: i64 = 2;
const MEANDER_X: u64 = 500;
const MEANDER_Z: u64 = 520;
const COURSE: u64 = 540;
const NONE: u32 = u32::MAX;

pub struct DrainageMap {
    seed: u64,
    side: usize,
    /// World coordinate of cell 0's corner, on both axes.
    origin: f64,
    /// Ground at each cell's center, in blocks above sea level.
    ground: Vec<f32>,
    /// The drained water surface: the ground, or higher in a lake.
    surface: Vec<f32>,
    /// The cell each cell drains into, or `NONE` for the sea and the world's edge.
    downstream: Vec<u32>,
    /// How many cells drain through each cell, itself included.
    flow: Vec<f32>,
    /// Cells under a lake.
    lake: Vec<bool>,
    /// River water surface at each cell: the lake's surface in a lake, otherwise
    /// never above the ground nor above any cell upstream.
    level: Vec<f32>,
    falls: HashMap<usize, Fall>,
}

/// The nearest lake to a column.
pub struct LakeSample {
    /// The lake's water surface, flat across the lake, in blocks above sea level.
    pub level: f64,
    /// The lowest the ground may be here: a bank one block above the water, on a
    /// round line about the lake, with gentle sides. Where the land around a lake
    /// falls away (toward the sea, down a valley), the bank holds the water in.
    pub bank: f64,
    /// Inside the bank's crest, where the lake's water stands over lower ground.
    pub inside: bool,
}

/// The nearest river to a column.
pub struct RiverSample {
    /// From the river's center line, in blocks.
    pub distance: f64,
    pub half_width: f64,
    surface: RiverSurface,
    pool_depth: f64,
}

impl RiverSample {
    pub fn level(&self) -> f64 {
        self.surface.top()
    }

    pub fn water(&self, material: FluidMaterial) -> FluidSurface {
        let number = match self.surface { RiverSurface::Stream(_) => material.source, RiverSurface::Falling { .. } => material.falling };
        FluidSurface { level: self.level(), number }
    }
}

impl DrainageMap {
    /// Samples `elevation` (blocks above sea level) at every cell center on all cores, then drains
    /// it. River levels are also kept under `elevation` at each river's bends.
    pub fn build(seed: u64, world_size: u32, elevation: impl Fn(f64, f64) -> f64 + Sync) -> Self {
        let side = (f64::from(world_size) / CELL_BLOCKS).ceil() as usize;
        let origin = -f64::from(world_size) / 2.0;
        let ground: Vec<f32> = (0..side * side)
            .into_par_iter()
            .map(|index| {
                let (x, z) = center(origin, side, index);
                elevation(x, z) as f32
            })
            .collect();
        let mut map = Self {
            seed,
            side,
            origin,
            surface: ground.clone(),
            ground,
            downstream: vec![NONE; side * side],
            flow: Vec::new(),
            lake: Vec::new(),
            level: Vec::new(),
            falls: HashMap::new(),
        };
        let order = map.flood();
        map.flow = map.accumulate(&order);
        map.lake = map.find_lakes();
        map.level = map.river_levels(&order, &elevation);
        map.falls = (0..map.side * map.side).into_par_iter().filter_map(|cell| map.fall_at(cell, &elevation).map(|fall| (cell, fall))).collect();
        map
    }

    fn fall_at(&self, cell: usize, elevation: &impl Fn(f64, f64) -> f64) -> Option<Fall> {
        if !self.carries_river(cell) { return None; }
        let down = self.downstream[cell] as usize;
        Fall::choose(self.seed, (cell, down), (f64::from(self.level[cell]), f64::from(self.level[down])), &self.course(cell, down), elevation)
    }

    /// The nearest river within reach of a column, if any.
    pub fn river_near(&self, x: f64, z: f64) -> Option<RiverSample> {
        let (wx, wz) = self.warp(x, z, MEANDER);
        let (cell_x, cell_z) = self.cell_of(wx, wz);
        let mut nearest: Option<RiverSample> = None;
        for dz in -RIVER_SEARCH..=RIVER_SEARCH {
            for dx in -RIVER_SEARCH..=RIVER_SEARCH {
                let sample = self.cell_at(cell_x + dx, cell_z + dz).and_then(|cell| self.river_segment(cell, wx, wz));
                nearest = closer(nearest, sample);
            }
        }
        nearest
    }

    /// The lake nearest a column, from the lake cells around it. Its water stays
    /// flat out to a round bank (wandering off round by `SHORE_WANDER`), so the
    /// shore follows the ground inside it instead of tracing the grid, and the
    /// water never steps down where the land beyond falls away.
    pub fn lake_near(&self, x: f64, z: f64) -> Option<LakeSample> {
        let (x, z) = self.warp(x, z, SHORE_WANDER);
        let (cell_x, cell_z) = self.cell_of(x, z);
        let mut nearest: Option<(f64, usize)> = None;
        for dz in -1..=1 {
            for dx in -1..=1 {
                let Some(cell) = self.cell_at(cell_x + dx, cell_z + dz).filter(|&cell| self.lake[cell]) else { continue };
                let (cx, cz) = center(self.origin, self.side, cell);
                let distance = (x - cx).hypot(z - cz);
                if nearest.is_none_or(|(closest, _)| distance < closest) {
                    nearest = Some((distance, cell));
                }
            }
        }
        let (distance, cell) = nearest?;
        let level = f64::from(self.surface[cell]);
        let from_crest = (distance - LAKE_REACH).abs();
        Some(LakeSample { level, bank: level + 1.0 - from_crest * BANK_SLOPE, inside: distance < LAKE_REACH })
    }

    /// Cells deep enough to hold a lake. A cell already spans 256 blocks, so
    /// every deep one keeps its water; shallower basins drain through a river cut.
    fn find_lakes(&self) -> Vec<bool> {
        (0..self.side * self.side).map(|cell| self.is_deep(cell)).collect()
    }

    /// River levels, upstream cells first: each level is the cell's ground (or its
    /// lake's surface), no higher than the ground at its river's bends, then
    /// lowered to the lowest level upstream, which cuts a channel through the rim
    /// of every basin that is not a lake.
    fn river_levels(&self, order: &[u32], elevation: &(impl Fn(f64, f64) -> f64 + Sync)) -> Vec<f32> {
        let mut level: Vec<f32> = (0..self.side * self.side)
            .into_par_iter()
            .map(|cell| {
                if self.lake[cell] {
                    return self.surface[cell];
                }
                let ground = self.ground[cell].max(0.0);
                if !self.carries_river(cell) {
                    return ground;
                }
                let bends = self.course(cell, self.downstream[cell] as usize);
                let lowest = bends[1..PIECES].iter().map(|&(x, z)| elevation(x, z)).fold(f64::INFINITY, f64::min);
                ground.min(lowest.max(0.0) as f32)
            })
            .collect();
        for &cell in order.iter().rev() {
            let down = self.downstream[cell as usize];
            if down != NONE && !self.lake[down as usize] {
                level[down as usize] = level[down as usize].min(level[cell as usize]);
            }
        }
        level
    }

    fn is_deep(&self, cell: usize) -> bool {
        self.surface[cell] > 0.0 && self.surface[cell] - self.ground[cell] >= LAKE_DEPTH
    }

    /// Moves a point by smooth noise up to `amount` blocks, so rivers wander and shores wiggle.
    fn warp(&self, x: f64, z: f64, amount: f64) -> (f64, f64) {
        let along = |stream: u64| amount * fractal_2d(self.seed, stream, x / 90.0, z / 90.0, 3);
        (x + along(MEANDER_X), z + along(MEANDER_Z))
    }

    /// How many drainage cells flow through the column's cell.
    pub fn flow_at(&self, x: f64, z: f64) -> f64 {
        let (cell_x, cell_z) = self.cell_of(x, z);
        self.cell_at(cell_x, cell_z).map_or(0.0, |cell| f64::from(self.flow[cell]))
    }

    /// Priority flood from the sea and the world's edge inward. Returns the cells in
    /// the order they were reached, lowest water first.
    fn flood(&mut self) -> Vec<u32> {
        let mut reached = vec![false; self.side * self.side];
        let mut queue = BinaryHeap::new();
        let shores: Vec<usize> = (0..self.side * self.side).filter(|&cell| self.ground[cell] <= 0.0 || self.on_edge(cell)).collect();
        for cell in shores {
            self.surface[cell] = self.ground[cell].max(0.0);
            reached[cell] = true;
            queue.push(Reverse((level_key(self.surface[cell]), cell as u32)));
        }
        let mut order = Vec::with_capacity(self.side * self.side);
        while let Some(Reverse((_, cell))) = queue.pop() {
            order.push(cell);
            for neighbor in self.neighbors(cell as usize).into_iter().flatten() {
                if !reached[neighbor] {
                    reached[neighbor] = true;
                    // A small rise keeps water moving across flat lake floors toward the outlet.
                    self.surface[neighbor] = self.ground[neighbor].max(self.surface[cell as usize] + 0.001);
                    self.downstream[neighbor] = cell;
                    queue.push(Reverse((level_key(self.surface[neighbor]), neighbor as u32)));
                }
            }
        }
        order
    }

    /// Adds each cell's flow into the one it drains into, highest cells first.
    fn accumulate(&self, order: &[u32]) -> Vec<f32> {
        let mut flow = vec![1.0f32; self.side * self.side];
        for &cell in order.iter().rev() {
            let down = self.downstream[cell as usize];
            if down != NONE {
                flow[down as usize] += flow[cell as usize];
            }
        }
        flow
    }

    /// Whether a river runs from the cell to the one it drains into. Inside a
    /// lake the water is already there: no channel across it.
    fn carries_river(&self, cell: usize) -> bool {
        let down = self.downstream[cell];
        down != NONE && self.flow[cell] >= RIVER_FLOW && !(self.lake[cell] && self.lake[down as usize])
    }

    /// The river from a cell to the one it drains into, measured from a point:
    /// the nearest straight piece of its course, the level sloping along it.
    fn river_segment(&self, cell: usize, x: f64, z: f64) -> Option<RiverSample> {
        if !self.carries_river(cell) {
            return None;
        }
        let down = self.downstream[cell] as usize;
        let points = self.course(cell, down);
        let (piece, along, distance) = (0..PIECES)
            .map(|piece| {
                let (along, distance) = to_piece(points[piece], points[piece + 1], (x, z));
                (piece, along, distance)
            })
            .min_by(|a, b| a.2.total_cmp(&b.2))
            .expect("a course has pieces");
        let share = (piece as f64 + along) / PIECES as f64;
        let (upper, lower) = (f64::from(self.level[cell]), f64::from(self.level[down]));
        let fall = self.falls.get(&cell).copied();
        let surface = fall.map_or(RiverSurface::Stream(upper + (lower - upper) * share), |fall| fall.surface(upper, lower, share));
        let pool = fall.map_or(0.0, |fall| fall.pool(share));
        let half_width = (1.5 + (f64::from(self.flow[cell] / RIVER_FLOW)).sqrt()).min(24.0);
        Some(RiverSample { distance, half_width: half_width * (1.0 + pool * 0.45), surface, pool_depth: pool * 3.0 })
    }

    /// A river's course from a cell's center to the center of the cell it
    /// drains into: the straight line split in halves `SPLITS` times, each new
    /// point pushed sideways by a roll of the seed and the two cells, so every
    /// chunk draws the same bends.
    fn course(&self, cell: usize, down: usize) -> [(f64, f64); PIECES + 1] {
        let mut points = [(0.0, 0.0); PIECES + 1];
        points[0] = center(self.origin, self.side, cell);
        points[PIECES] = center(self.origin, self.side, down);
        let mut step = PIECES;
        while step > 1 {
            let half = step / 2;
            for start in (0..PIECES).step_by(step) {
                let ((ax, az), (bx, bz)) = (points[start], points[start + step]);
                let push = BEND * (2.0 * roll(self.seed, COURSE, cell as i64, down as i64, (start + half) as i64) - 1.0);
                points[start + half] = ((ax + bx) / 2.0 - (bz - az) * push, (az + bz) / 2.0 + (bx - ax) * push);
            }
            step = half;
        }
        points
    }

    fn cell_of(&self, x: f64, z: f64) -> (i64, i64) {
        (((x - self.origin) / CELL_BLOCKS).floor() as i64, ((z - self.origin) / CELL_BLOCKS).floor() as i64)
    }

    fn cell_at(&self, cell_x: i64, cell_z: i64) -> Option<usize> {
        let inside = |value: i64| (0..self.side as i64).contains(&value);
        (inside(cell_x) && inside(cell_z)).then(|| cell_z as usize * self.side + cell_x as usize)
    }

    fn on_edge(&self, cell: usize) -> bool {
        let (cell_x, cell_z) = (cell % self.side, cell / self.side);
        cell_x == 0 || cell_z == 0 || cell_x == self.side - 1 || cell_z == self.side - 1
    }

    /// The eight cells around a cell (`None` past the world's edge).
    fn neighbors(&self, cell: usize) -> [Option<usize>; 8] {
        let (cell_x, cell_z) = ((cell % self.side) as i64, (cell / self.side) as i64);
        let steps = [(-1, -1), (0, -1), (1, -1), (-1, 0), (1, 0), (-1, 1), (0, 1), (1, 1)];
        steps.map(|(dx, dz)| self.cell_at(cell_x + dx, cell_z + dz))
    }
}

/// Carves a river into the ground (blocks above sea level): a bowl-shaped bed
/// under the water, and banks that ease down toward it, so rivers sit in their
/// own valleys. Returns the new ground and, inside the channel, the water level.
pub fn carve_river(ground: f64, river: &RiverSample) -> (f64, Option<f64>) {
    let (distance, half_width, level) = (river.distance, river.half_width, river.surface.bed());
    if distance <= half_width {
        let depth = (1.5 + half_width * 0.3).min(6.0) + river.pool_depth;
        let bed = level - depth * (1.0 - (distance / half_width).powi(2));
        return (ground.min(bed), Some(river.level()));
    }
    let bank = river_bank(half_width);
    if distance >= half_width + bank {
        return (ground, None);
    }
    let ease = smoothstep(half_width, half_width + bank, distance);
    let bank_top = level + 1.0;
    (bank_top + (ground - bank_top) * ease, None)
}

/// How far a river's banks reach past its water, in blocks, easing the ground down to it.
pub fn river_bank(half_width: f64) -> f64 {
    half_width * 1.5 + 10.0
}

/// How far along a straight piece (0 to 1) the point nearest to `(x, z)` lies, and its distance.
fn to_piece((ax, az): (f64, f64), (bx, bz): (f64, f64), (x, z): (f64, f64)) -> (f64, f64) {
    let (dx, dz) = (bx - ax, bz - az);
    let along = (((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz).max(1e-9)).clamp(0.0, 1.0);
    let (px, pz) = (ax + dx * along - x, az + dz * along - z);
    (along, (px * px + pz * pz).sqrt())
}

/// The world position of a cell's center.
fn center(origin: f64, side: usize, cell: usize) -> (f64, f64) {
    let along = |index: usize| origin + (index as f64 + 0.5) * CELL_BLOCKS;
    (along(cell % side), along(cell / side))
}

/// Orders water levels in the flood queue; equal levels fall back to the cell index, so the result never depends on timing.
fn level_key(level: f32) -> i64 {
    (f64::from(level) * 1000.0).round() as i64
}

/// The river whose bank is closer, so wide rivers win over nearby streams.
fn closer(current: Option<RiverSample>, candidate: Option<RiverSample>) -> Option<RiverSample> {
    match (current, candidate) {
        (Some(a), Some(b)) => Some(if b.distance - b.half_width < a.distance - a.half_width { b } else { a }),
        (a, b) => a.or(b),
    }
}
