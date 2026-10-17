//! The land's own relief on top of the terrain's broad shape: rolling hills,
//! escarpments, crags and small bumps, as rough as each land biome's `relief`
//! asks. A column blends the relief of the biomes whose climate is close to its
//! own, so the ground changes gently across a biome border instead of stepping.
//! Worked out per column from local noise only (Rule 4).

use content::{BiomePlace, Climate, Content, ContentId, Realistic, Relief};

use super::biomes::{ClimateSample, climate_distance, sea_level_climate, variety_at};
use super::noise::{fractal_2d, smoothstep};

const BOLD_HILLS: u64 = 280;
const HILL_AREAS: u64 = 290;
const CLIFFS: u64 = 700;
const CLIFF_AREAS: u64 = 710;
const CLIFF_WARP_X: u64 = 720;
const CLIFF_WARP_Z: u64 = 730;
const CRAGS: u64 = 740;
const CRAG_AREAS: u64 = 750;
const CRAG_GRAIN: u64 = 760;
const BUMPS: u64 = 770;
const COAST_KIND: u64 = 780;
const BLUFF_EDGE: u64 = 790;
const BLUFF_HEIGHT: u64 = 800;
const DUNES: u64 = 810;
const BLUFF_GRAIN: u64 = 840;
const CLIFF_GRAIN_X: u64 = 820;
const CLIFF_GRAIN_Z: u64 = 830;

/// The rolling hills (`hill_height`, `hill_spacing` in the world's terrain) come in
/// areas about this wide, in blocks, from flat to fully hilly...
const HILL_AREA_SIZE: f64 = 1800.0;
/// ...and the flattest areas keep this share of the hills' height.
const FLATTEST: f64 = 0.15;
/// Hills grow in between these heights above sea level, so beaches stay low.
const HILL_SHORE: [f64; 2] = [1.0, 7.0];

/// Biomes this much farther in climate than the closest one still lend their relief, fading out.
const BLEND_BAND: f64 = 0.1;
/// Over how many blocks below a high biome's `above` its relief fades in.
const ABOVE_FADE: f64 = 30.0;

/// Escarpments: areas about this wide hold them...
const CLIFF_AREA_SIZE: f64 = 1400.0;
/// ...their levels wander about this far apart...
const CLIFF_SIZE: f64 = 380.0;
/// ...and step up over this share of a level, which makes the face a few blocks wide.
const CLIFF_EDGE: f64 = 0.035;
/// At most this many steps up: higher, the ground stays level.
const CLIFF_LEVELS: f64 = 3.0;
/// The steps begin this many blocks above the sea, so a coast can rise in a bluff behind a narrow beach.
const CLIFF_SHORE: [f64; 2] = [0.5, 4.0];

/// Crags: areas about this wide hold them, each crag about `CRAG_SIZE` across.
const CRAG_AREA_SIZE: f64 = 700.0;
const CRAG_SIZE: f64 = 34.0;
const CRAG_SHORE: [f64; 2] = [2.0, 10.0];

/// Coasts change kind (bluffs, plain beaches, dunes) every few kilometers along the shore.
const COAST_SIZE: f64 = 1600.0;
/// A bluff rises where the ground is `BLUFF_FOOT` above the sea, behind a beach
/// of varying width. Its foot is jagged by `BLUFF_JAG` blocks of height in grains
/// about `BLUFF_GRAIN_SIZE` wide, which also makes it steep, and it rises over `BLUFF_RISE`...
const BLUFF_FOOT: [f64; 2] = [1.0, 3.0];
const BLUFF_JAG: f64 = 0.8;
const BLUFF_GRAIN_SIZE: f64 = 16.0;
const BLUFF_RISE: f64 = 0.3;
/// ...to between these heights.
const BLUFF_HEIGHTS: [f64; 2] = [5.0, 18.0];
/// Coastal dunes: this high at most, about `DUNE_SIZE` apart, on low ground near the sea.
const DUNE_HEIGHT: f64 = 4.0;
const DUNE_SIZE: f64 = 22.0;
const DUNE_GROUND: [f64; 4] = [0.3, 1.5, 6.0, 14.0];

/// Small bumps about this wide, from just above the sea.
const BUMP_SIZE: f64 = 13.0;
const BUMP_SHORE: [f64; 2] = [0.3, 2.5];

/// A land biome's climate and relief.
struct ReliefBiome {
    climate: (f64, f64, f64),
    above: f64,
    relief: Relief,
}

pub struct ReliefPlan {
    biomes: Vec<ReliefBiome>,
    climate_scale: f64,
    cooling_per_block: f64,
    hill_height: f64,
    hill_spacing: f64,
}

/// The relief knobs at one column, blended across nearby climates.
#[derive(Default)]
struct Mix {
    hills: f64,
    cliffs: f64,
    crags: f64,
    roughness: f64,
}

impl ReliefPlan {
    /// The land biomes picked by climate alone (no landform's), whose relief shapes the ground.
    pub fn new(ids: &[ContentId], climate: &Climate, shape: &Realistic, content: &Content) -> Result<Self, String> {
        let mut biomes = Vec::new();
        for id in ids {
            let biome = content.biome(id.as_str()).ok_or_else(|| format!("no biome '{id}'"))?;
            if biome.place == BiomePlace::Land && biome.landform.is_none() {
                let climate = (f64::from(biome.temperature), f64::from(biome.humidity), f64::from(biome.variety));
                biomes.push(ReliefBiome { climate, above: f64::from(biome.above), relief: biome.relief });
            }
        }
        Ok(Self {
            biomes,
            climate_scale: f64::from(climate.scale),
            cooling_per_block: f64::from(climate.cooling_per_block),
            hill_height: f64::from(shape.hill_height),
            hill_spacing: f64::from(shape.hill_spacing),
        })
    }

    /// How much the relief raises ground `ground` blocks above sea level (before it).
    pub fn at(&self, seed: u64, x: f64, z: f64, ground: f64) -> f64 {
        if ground <= BUMP_SHORE[0] {
            return 0.0;
        }
        let mix = self.mix(seed, x, z, ground);
        let fade = |[low, high]: [f64; 2]| smoothstep(low, high, ground);
        let mut rise = 0.0;
        if mix.hills > 0.0 {
            rise += mix.hills * self.rolling_hills(seed, x, z) * fade(HILL_SHORE);
        }
        if mix.cliffs > 0.0 {
            rise += mix.cliffs * escarpments(seed, x, z) * fade(CLIFF_SHORE);
        }
        if mix.crags > 0.0 {
            rise += mix.crags * crags(seed, x, z) * fade(CRAG_SHORE);
        }
        rise += coast(seed, x, z, ground);
        if mix.roughness > 0.0 {
            rise += mix.roughness * (0.5 + 0.5 * fractal_2d(seed, BUMPS, x / BUMP_SIZE, z / BUMP_SIZE, 2)) * fade(BUMP_SHORE);
        }
        rise
    }

    /// The relief of the biomes whose climate (at sea level, cooled by `ground`'s
    /// height) is within `BLEND_BAND` of the closest, weighted by how close.
    fn mix(&self, seed: u64, x: f64, z: f64, ground: f64) -> Mix {
        let (temperature, humidity) = sea_level_climate(seed, self.climate_scale, x, z);
        let climate = ClimateSample {
            temperature: (temperature - self.cooling_per_block * ground).clamp(0.0, 1.0),
            humidity: humidity.clamp(0.0, 1.0),
            variety: variety_at(seed, self.climate_scale, x, z).clamp(0.0, 1.0),
        };
        // A high biome counts as farther away the further the ground is below its `above`, so its relief fades in.
        let distances: Vec<f64> = self
            .biomes
            .iter()
            .map(|biome| climate_distance(biome.climate, climate) + BLEND_BAND * (1.0 - smoothstep(biome.above - ABOVE_FADE, biome.above, ground)))
            .collect();
        let closest = distances.iter().copied().fold(f64::INFINITY, f64::min);
        let (mut mix, mut total) = (Mix::default(), 0.0);
        for (biome, distance) in self.biomes.iter().zip(distances) {
            let weight = (1.0 - (distance - closest) / BLEND_BAND).max(0.0);
            if weight > 0.0 {
                let relief = biome.relief;
                mix.hills += weight * f64::from(relief.hills);
                mix.cliffs += weight * f64::from(relief.cliffs);
                mix.crags += weight * f64::from(relief.crags);
                mix.roughness += weight * f64::from(relief.roughness);
                total += weight;
            }
        }
        if total > 0.0 {
            for knob in [&mut mix.hills, &mut mix.cliffs, &mut mix.crags, &mut mix.roughness] {
                *knob /= total;
            }
        }
        mix
    }

    /// Rolling hills `hill_height` high and about `hill_spacing` apart, in areas from flat to fully hilly.
    fn rolling_hills(&self, seed: u64, x: f64, z: f64) -> f64 {
        if self.hill_height <= 0.0 {
            return 0.0;
        }
        let areas = fractal_2d(seed, HILL_AREAS, x / HILL_AREA_SIZE, z / HILL_AREA_SIZE, 2);
        let area = FLATTEST + (1.0 - FLATTEST) * smoothstep(-0.25, 0.35, areas);
        let bumps = smoothstep(-0.35, 0.55, fractal_2d(seed, BOLD_HILLS, x / self.hill_spacing, z / self.hill_spacing, 2));
        self.hill_height * area * bumps
    }
}

/// Escarpments, as a number of levels of one block each (times the biome's
/// `cliffs`): level ground in wide steps, each rising over a few blocks, the
/// edges wandering, in some areas only.
fn escarpments(seed: u64, x: f64, z: f64) -> f64 {
    let areas = smoothstep(-0.25, 0.1, fractal_2d(seed, CLIFF_AREAS, x / CLIFF_AREA_SIZE, z / CLIFF_AREA_SIZE, 2));
    if areas <= 0.0 {
        return 0.0;
    }
    // A broad wander and a fine one, so faces bend and jag instead of following smooth arcs.
    let warp = |broad: u64, fine: u64| 28.0 * fractal_2d(seed, broad, x / 90.0, z / 90.0, 2) + 7.0 * fractal_2d(seed, fine, x / 18.0, z / 18.0, 2);
    let (wx, wz) = (x + warp(CLIFF_WARP_X, CLIFF_GRAIN_X), z + warp(CLIFF_WARP_Z, CLIFF_GRAIN_Z));
    let levels = 7.0 * (fractal_2d(seed, CLIFFS, wx / CLIFF_SIZE, wz / CLIFF_SIZE, 3) + 0.15);
    if levels <= 0.0 {
        return 0.0;
    }
    let levels = levels.min(CLIFF_LEVELS);
    let step = levels.floor() + smoothstep(1.0 - CLIFF_EDGE, 1.0, levels.fract());
    areas * step
}

/// Crags, from 0 to about 1 (times the biome's `crags`): rounded rocky knobs
/// with steep sides, highest in the middle and a little ragged on top, in some
/// areas only. Smooth noise and a wide edge, so a knob never splits into needles.
fn crags(seed: u64, x: f64, z: f64) -> f64 {
    let areas = smoothstep(0.1, 0.4, fractal_2d(seed, CRAG_AREAS, x / CRAG_AREA_SIZE, z / CRAG_AREA_SIZE, 2));
    if areas <= 0.0 {
        return 0.0;
    }
    let knobs = fractal_2d(seed, CRAGS, x / CRAG_SIZE, z / CRAG_SIZE, 2);
    let rise = smoothstep(0.18, 0.42, knobs);
    if rise <= 0.0 {
        return 0.0;
    }
    let grain = fractal_2d(seed, CRAG_GRAIN, x / 7.0, z / 7.0, 2);
    areas * rise * (1.0 + 0.12 * grain)
}

/// The coast's own shape on low ground: in some stretches a bluff rising steeply
/// behind a beach of varying width (and keeping the land behind it that much
/// higher), in others low dunes, and plain beaches between them.
fn coast(seed: u64, x: f64, z: f64, ground: f64) -> f64 {
    let kind = fractal_2d(seed, COAST_KIND, x / COAST_SIZE, z / COAST_SIZE, 2);
    let bluffs = smoothstep(0.05, 0.25, kind);
    let dunes = smoothstep(0.05, 0.25, -kind);
    let mut rise = 0.0;
    if bluffs > 0.0 {
        let foot = BLUFF_FOOT[0] + (BLUFF_FOOT[1] - BLUFF_FOOT[0]) * (0.5 + 0.5 * fractal_2d(seed, BLUFF_EDGE, x / 70.0, z / 70.0, 3));
        let height = BLUFF_HEIGHTS[0] + (BLUFF_HEIGHTS[1] - BLUFF_HEIGHTS[0]) * (0.5 + 0.5 * fractal_2d(seed, BLUFF_HEIGHT, x / 400.0, z / 400.0, 2));
        let jag = BLUFF_JAG * fractal_2d(seed, BLUFF_GRAIN, x / BLUFF_GRAIN_SIZE, z / BLUFF_GRAIN_SIZE, 2);
        rise += bluffs * height * smoothstep(foot, foot + BLUFF_RISE, ground + jag);
    }
    if dunes > 0.0 && ground < DUNE_GROUND[3] {
        let [low, full, fading, gone] = DUNE_GROUND;
        let band = smoothstep(low, full, ground) * (1.0 - smoothstep(fading, gone, ground));
        let ridges = (0.5 + 0.5 * fractal_2d(seed, DUNES, x / DUNE_SIZE, z / DUNE_SIZE, 2)).powi(2);
        rise += dunes * band * DUNE_HEIGHT * ridges;
    }
    rise
}
