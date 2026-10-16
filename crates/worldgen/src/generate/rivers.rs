//! Rivers and lakes from a drainage map. Once per world, a coarse grid of the
//! terrain is flooded inward from the sea (priority flood), so every cell drains
//! downhill to the sea, and cells in a closed basin fill up to where it spills
//! over. Only large, deep basins keep their water as lakes; a river cuts
//! through the rim of a smaller one, so its water never stands above the
//! ground. Flow adds up downstream, and a cell with enough flow carries a river
//! along the line to the cell it drains into. The map comes from
//! the seed alone, so it is the same every time; every chunk reads it and none
//! waits for another (Rule 4).

use std::cmp::Reverse;
use std::collections::BinaryHeap;

use rayon::prelude::*;

use super::noise::fractal_2d;

/// Blocks along each side of a drainage cell.
pub const CELL_BLOCKS: f64 = 64.0;
/// Cells that drain through a cell before it carries a river.
const RIVER_FLOW: f32 = 160.0;
/// How deep a basin must be (in blocks, at a cell's center) to hold a lake.
const LAKE_DEPTH: f32 = 6.0;
/// Fewest connected deep cells that make a lake; smaller basins drain through a river cut.
const LAKE_CELLS: usize = 6;
/// Distance from a lake cell's center (in blocks) where its level starts to sink, and how fast.
const LAKE_REACH: f64 = 40.0;
const LAKE_SINK: f64 = 0.2;
/// How far rivers wander off the straight line between cells, in blocks.
const MEANDER: f64 = 22.0;
/// How far lake shores wander off their round shape, in blocks.
const SHORE_WANDER: f64 = 45.0;
const MEANDER_X: u64 = 500;
const MEANDER_Z: u64 = 520;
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
}

/// The nearest river to a column.
pub struct RiverSample {
    /// From the river's center line, in blocks.
    pub distance: f64,
    pub half_width: f64,
    /// Water surface, in blocks above sea level.
    pub level: f64,
}

impl DrainageMap {
    /// Samples `elevation` (blocks above sea level) at every cell center on all cores, then drains it.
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
        };
        let order = map.flood();
        map.flow = map.accumulate(&order);
        map.lake = map.find_lakes();
        map.level = map.river_levels(&order);
        map
    }

    /// The nearest river within reach of a column, if any.
    pub fn river_near(&self, x: f64, z: f64) -> Option<RiverSample> {
        let (wx, wz) = self.warp(x, z, MEANDER);
        let (cell_x, cell_z) = self.cell_of(wx, wz);
        let mut nearest: Option<RiverSample> = None;
        for dz in -1..=1 {
            for dx in -1..=1 {
                let sample = self.cell_at(cell_x + dx, cell_z + dz).and_then(|cell| self.river_segment(cell, wx, wz));
                nearest = closer(nearest, sample);
            }
        }
        nearest
    }

    /// The water surface of a lake near a column, in blocks above sea level. Past a lake cell's center
    /// the level sinks with distance, so the shore follows the ground and rounds
    /// off instead of tracing the grid.
    pub fn lake_level(&self, x: f64, z: f64) -> Option<f64> {
        let (x, z) = self.warp(x, z, SHORE_WANDER);
        let (cell_x, cell_z) = self.cell_of(x, z);
        let mut level: Option<f64> = None;
        for dz in -1..=1 {
            for dx in -1..=1 {
                let Some(cell) = self.cell_at(cell_x + dx, cell_z + dz).filter(|&cell| self.lake[cell]) else { continue };
                let (cx, cz) = center(self.origin, self.side, cell);
                let reach = ((x - cx).hypot(z - cz) - LAKE_REACH).max(0.0);
                let here = f64::from(self.surface[cell]) - reach * LAKE_SINK;
                level = Some(level.map_or(here, |level| level.max(here)));
            }
        }
        level
    }

    /// Groups of connected deep cells; each group of at least `LAKE_CELLS` is a lake.
    fn find_lakes(&self) -> Vec<bool> {
        let mut lake = vec![false; self.side * self.side];
        let mut seen = vec![false; self.side * self.side];
        for start in 0..self.side * self.side {
            if seen[start] || !self.is_deep(start) {
                continue;
            }
            seen[start] = true;
            let mut group = vec![start];
            let mut next = 0;
            while next < group.len() {
                for neighbor in self.neighbors(group[next]).into_iter().flatten() {
                    if !seen[neighbor] && self.is_deep(neighbor) {
                        seen[neighbor] = true;
                        group.push(neighbor);
                    }
                }
                next += 1;
            }
            if group.len() >= LAKE_CELLS {
                group.into_iter().for_each(|cell| lake[cell] = true);
            }
        }
        lake
    }

    /// River levels, upstream cells first: each level is the cell's ground (or its
    /// lake's surface), lowered to the lowest level upstream, which cuts a channel
    /// through the rim of every basin that is not a lake.
    fn river_levels(&self, order: &[u32]) -> Vec<f32> {
        let mut level: Vec<f32> =
            (0..self.side * self.side).map(|cell| if self.lake[cell] { self.surface[cell] } else { self.ground[cell].max(0.0) }).collect();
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

    /// The river from a cell to the one it drains into, measured from a point.
    fn river_segment(&self, cell: usize, x: f64, z: f64) -> Option<RiverSample> {
        let down = self.downstream[cell];
        // Inside a lake the water is already there: no channel across it.
        if down == NONE || self.flow[cell] < RIVER_FLOW || (self.lake[cell] && self.lake[down as usize]) {
            return None;
        }
        let (ax, az) = center(self.origin, self.side, cell);
        let (bx, bz) = center(self.origin, self.side, down as usize);
        let (dx, dz) = (bx - ax, bz - az);
        let along = (((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz)).clamp(0.0, 1.0);
        let (px, pz) = (ax + dx * along - x, az + dz * along - z);
        let level = f64::from(self.level[cell]) + f64::from(self.level[down as usize] - self.level[cell]) * along;
        let half_width = (1.5 + (f64::from(self.flow[cell] / RIVER_FLOW)).sqrt()).min(24.0);
        Some(RiverSample { distance: (px * px + pz * pz).sqrt(), half_width, level })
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
    let RiverSample { distance, half_width, level } = *river;
    if distance <= half_width {
        let depth = (1.5 + half_width * 0.3).min(6.0);
        let bed = level - depth * (1.0 - (distance / half_width).powi(2));
        return (ground.min(bed), Some(level));
    }
    let bank = half_width * 1.5 + 10.0;
    if distance >= half_width + bank {
        return (ground, None);
    }
    let t = ((distance - half_width) / bank).clamp(0.0, 1.0);
    let ease = t * t * (3.0 - 2.0 * t);
    let bank_top = level + 1.0;
    (bank_top + (ground - bank_top) * ease, None)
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
