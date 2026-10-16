//! The `realistic` terrain: continents and islands in an ocean that rings the
//! world, lowlands rising to eroded mountain ranges. Built from local noise
//! only, so any column can be computed on its own (Rule 4).

use content::Realistic;

use super::noise::{eroded_ridges, fractal_2d, gullies};
use super::palette::Palette;
use super::random::{FLOOR, between, roll};

/// Separate noise streams for each layer of the shape.
const CONTINENTS: u64 = 100;
const ISLANDS: u64 = 120;
const WARP_X: u64 = 140;
const WARP_Z: u64 = 160;
const RANGES: u64 = 180;
const RIDGES: u64 = 200;
const HILLS: u64 = 220;
const CHAINS: u64 = 240;
const GULLIES: u64 = 260;

/// How far apart, in blocks, the slope of the mountains is sampled for gullies.
const SLOPE_STEP: f64 = 6.0;

/// Height above sea level (negative below) by continentalness, from the deep
/// ocean to inland highlands. Mountains come on top. Heights are shares of the
/// ocean depth below 0 and blocks above 0.
const SHELF: [(f64, f64); 9] = [
    (-1.0, -1.0),
    (-0.45, -0.8),
    (-0.18, -0.3),
    (-0.04, -0.04),
    (0.0, 0.01),
    (0.08, 8.0),
    (0.25, 34.0),
    (0.5, 70.0),
    (1.0, 110.0),
];

pub struct TerrainPlan {
    shape: Realistic,
    half_size: f64,
    pub stone: u16,
    pub water: u16,
    floor: u16,
}

/// What the terrain looks like at one column, before biomes dress it.
#[derive(Clone, Copy)]
pub struct Shape {
    /// Height of the top solid block, in blocks above sea level (negative below).
    pub elevation: f64,
    /// From about -1 (deep ocean) through 0 (coast) to 1 (deep inland).
    pub continentalness: f64,
}

impl TerrainPlan {
    pub fn new(shape: &Realistic, world_size: u32, palette: &Palette) -> Result<Self, String> {
        Ok(Self {
            stone: palette.number(&shape.stone)?,
            water: palette.number(&shape.water)?,
            floor: palette.number(&shape.floor)?,
            half_size: f64::from(world_size) / 2.0,
            shape: shape.clone(),
        })
    }

    pub fn cliff_slope(&self) -> f64 {
        f64::from(self.shape.cliff_slope)
    }

    /// The terrain shape at a column.
    pub fn shape(&self, seed: u64, x: f64, z: f64) -> Shape {
        let continentalness = self.continentalness(seed, x, z);
        let lowland = shelf_height(continentalness, f64::from(self.shape.ocean_depth));
        let elevation = lowland + smoothstep(0.0, 0.15, continentalness) * self.land_relief(seed, x, z);
        let peak = f64::from(self.shape.mountain_height);
        // Ease the highest peaks toward the cap instead of flattening them.
        let elevation = if elevation > 0.0 { peak * (elevation / peak).tanh() } else { elevation };
        Shape { elevation, continentalness }
    }

    /// Layers of bedrock-like floor at the bottom of a column.
    pub fn floor_depth(&self, seed: u64, x: i64, z: i64) -> i32 {
        between(roll(seed, FLOOR, x, z, 0), self.shape.floor_depth) as i32
    }

    pub fn floor(&self) -> u16 {
        self.floor
    }

    /// Large continents plus islands of many sizes, pushed under water near
    /// the world's edge so an ocean rings the map.
    fn continentalness(&self, seed: u64, x: f64, z: f64) -> f64 {
        let size = f64::from(self.shape.continent_size);
        let warp = size * 0.35;
        let wx = x + warp * fractal_2d(seed, WARP_X, x / size, z / size, 3);
        let wz = z + warp * fractal_2d(seed, WARP_Z, x / size, z / size, 3);
        let continents = fractal_2d(seed, CONTINENTS, wx / size, wz / size, 6);
        let islands = fractal_2d(seed, ISLANDS, wx / (size * 0.18), wz / (size * 0.18), 4);
        let base = 1.6 * continents + 0.45 * islands.max(0.0).powf(1.5) + 0.55;
        base - self.edge_drop(x, z)
    }

    /// 0 inside the world, rising to 2 at the edge, across the ocean border.
    fn edge_drop(&self, x: f64, z: f64) -> f64 {
        let border = f64::from(self.shape.ocean_border);
        let to_edge = self.half_size - x.abs().max(z.abs());
        if border <= 0.0 || to_edge >= border {
            return 0.0;
        }
        let t = 1.0 - to_edge.max(0.0) / border;
        2.0 * t * t
    }

    /// Land relief: mountain ranges cut by gullies, plus gentle hills everywhere.
    fn land_relief(&self, seed: u64, x: f64, z: f64) -> f64 {
        let spacing = f64::from(self.shape.ridge_spacing);
        let mountains = self.mountains(seed, x, z);
        let slope_x = (self.mountains(seed, x + SLOPE_STEP, z) - mountains) / SLOPE_STEP;
        let slope_z = (self.mountains(seed, x, z + SLOPE_STEP) - mountains) / SLOPE_STEP;
        let hills = 0.5 + 0.5 * fractal_2d(seed, HILLS, x / (spacing * 0.35), z / (spacing * 0.35), 5);
        mountains + self.carve_gullies(seed, x, z, mountains, slope_x, slope_z) + 24.0 * hills
    }

    /// Mountain ranges in blocks: long chains several kilometers across, with
    /// finer eroded ridges gathered along them.
    fn mountains(&self, seed: u64, x: f64, z: f64) -> f64 {
        let spacing = f64::from(self.shape.ridge_spacing);
        let peak = f64::from(self.shape.mountain_height);
        let ranges = smoothstep(-0.35, 0.15, fractal_2d(seed, RANGES, x / (spacing * 12.0), z / (spacing * 12.0), 3));
        let chains = eroded_ridges(seed, CHAINS, x / (spacing * 6.0), z / (spacing * 6.0), 4);
        let ridges = eroded_ridges(seed, RIDGES, x / spacing, z / spacing, 8);
        let detail = 0.2 + 0.8 * ridges;
        peak * 3.6 * ranges * chains.powf(1.5) * detail * detail
    }

    /// Channels running straight down the mountainsides at three scales, deepest
    /// on steep, high ground, like water erosion.
    fn carve_gullies(&self, seed: u64, x: f64, z: f64, mountains: f64, slope_x: f64, slope_z: f64) -> f64 {
        let steepness = (slope_x * slope_x + slope_z * slope_z).sqrt();
        if steepness < 1e-6 {
            return 0.0;
        }
        let peak = f64::from(self.shape.mountain_height);
        let (along_x, along_z) = (slope_x / steepness, slope_z / steepness);
        let (mut scale, mut depth, mut carved) = (f64::from(self.shape.ridge_spacing) * 0.2, peak * 0.12, 0.0);
        for octave in 0..3 {
            carved += depth * gullies(seed, GULLIES + octave, x / scale, z / scale, along_x, along_z);
            scale *= 0.5;
            depth *= 0.5;
        }
        carved * smoothstep(0.02, 0.35, steepness) * (2.0 * mountains / peak).min(1.0)
    }
}

/// Follows the `SHELF` curve, scaling its ocean part by the ocean depth.
fn shelf_height(continentalness: f64, ocean_depth: f64) -> f64 {
    let c = continentalness.clamp(-1.0, 1.0);
    let scale = |height: f64| if height < 0.0 { height * ocean_depth } else { height };
    for pair in SHELF.windows(2) {
        let ((c0, h0), (c1, h1)) = (pair[0], pair[1]);
        if c <= c1 {
            let t = (c - c0) / (c1 - c0);
            return scale(h0) + (scale(h1) - scale(h0)) * t;
        }
    }
    scale(SHELF[SHELF.len() - 1].1)
}

fn smoothstep(edge0: f64, edge1: f64, x: f64) -> f64 {
    let t = ((x - edge0) / (edge1 - edge0)).clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}
