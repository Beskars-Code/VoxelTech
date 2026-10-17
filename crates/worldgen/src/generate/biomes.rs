//! Climate and biomes: temperature, humidity and variety maps (colder higher
//! up), and the biome that fits each place best. Where a landform stands, its
//! own biomes win. Near a border, places take one of the two closest biomes in
//! small clumps, so biomes blend instead of meeting in a line.

use content::{BiomePlace, Climate, Content, ContentId, Rgb};

use super::cover::CoverKind;
use super::features::LayerKind;
use super::noise::fractal_2d;
use super::palette::Palette;
use super::surface::{PatchKind, StrataKind};
use super::landforms::LandformAt;

const TEMPERATURE: u64 = 300;
const HUMIDITY: u64 = 320;
const JITTER: u64 = 340;
/// How far the climate wanders up or down over a few tens of blocks, on top of its broad fields.
pub const CLIMATE_JITTER: f64 = 0.04;
const BLEND: u64 = 360;
const VARIETY: u64 = 380;

/// How far temperature and humidity swing from the middle (0.5); wide enough that hot and cold both cover real ground.
const CLIMATE_SPREAD: f64 = 1.1;
/// Variety changes over this share of the climate's distance, so biomes take turns within one climate.
const VARIETY_SCALE: f64 = 0.4;
const VARIETY_SPREAD: f64 = 1.0;
/// How much a difference in variety counts against one in temperature or humidity.
const VARIETY_WEIGHT: f64 = 0.5;

/// How close (in climate distance) the second-best biome must be to mix in.
const BLEND_BAND: f64 = 0.06;
/// Size of the clumps a blended border mixes in, in blocks.
const BLEND_CLUMPS: f64 = 7.0;
/// How many blocks the lower edge of a high biome (`above`) wanders, so it blends too.
const ABOVE_BLEND: f64 = 12.0;

/// How close to sea level (in blocks) a column must be to count as shore.
const SHORE_BAND: f64 = 2.5;

pub struct BiomeKind {
    pub name: String,
    pub map_color: Rgb,
    place: BiomePlace,
    temperature: f64,
    humidity: f64,
    variety: f64,
    /// Index into the world's landforms.
    landform: Option<usize>,
    pub surface: u16,
    pub patches: Vec<PatchKind>,
    pub soil: u16,
    pub soil_depth: [u32; 2],
    pub strata: Option<StrataKind>,
    /// Lowest ground, in blocks above sea level, the biome appears on.
    above: f64,
    /// Block on top of the water (ice), when the water freezes.
    pub frozen_water: Option<u16>,
    pub features: Vec<LayerKind>,
    /// Plants on single blocks, tried in order.
    pub cover: Vec<CoverKind>,
}

pub struct BiomePlan {
    pub kinds: Vec<BiomeKind>,
    scale: f64,
    cooling_per_block: f64,
}

/// The climate at one column.
#[derive(Clone, Copy)]
pub struct ClimateSample {
    /// 0 (frozen) to 1 (hot), after cooling with altitude.
    pub temperature: f64,
    /// 0 (dry) to 1 (wet).
    pub humidity: f64,
    /// 0 to 1: which of the biomes of a similar climate a place gets.
    pub variety: f64,
}

impl BiomePlan {
    pub fn new(ids: &[ContentId], landforms: &[ContentId], climate: &Climate, content: &Content, palette: &Palette) -> Result<Self, String> {
        let mut kinds = Vec::new();
        for id in ids {
            let biome = content.biome(id.as_str()).ok_or_else(|| format!("no biome '{id}'"))?;
            let features = biome.features.iter().map(|layer| LayerKind::new(layer, content, palette)).collect::<Result<_, _>>()?;
            let cover = biome.ground_cover.iter().map(|cover| CoverKind::new(cover, content, palette)).collect::<Result<_, _>>()?;
            let landform = biome.landform.as_ref().map(|landform| landforms.iter().position(|id| id == landform).ok_or("checked at load"));
            kinds.push(BiomeKind {
                name: biome.name.clone(),
                map_color: biome.map_rgb(),
                place: biome.place,
                temperature: f64::from(biome.temperature),
                humidity: f64::from(biome.humidity),
                variety: f64::from(biome.variety),
                landform: landform.transpose()?,
                surface: palette.number(&biome.surface)?,
                patches: biome.surface_patches.iter().map(|patch| PatchKind::new(patch, palette)).collect::<Result<_, _>>()?,
                soil: palette.number(&biome.soil)?,
                soil_depth: biome.soil_depth,
                strata: biome.strata.as_ref().map(|strata| StrataKind::new(strata, palette)).transpose()?,
                above: f64::from(biome.above),
                frozen_water: biome.frozen_water.as_deref().map(|ice| palette.number(ice)).transpose()?,
                features,
                cover,
            });
        }
        Ok(Self { kinds, scale: f64::from(climate.scale), cooling_per_block: f64::from(climate.cooling_per_block) })
    }

    /// Climate at a column whose ground sits `elevation` blocks above sea level.
    pub fn climate(&self, seed: u64, x: f64, z: f64, elevation: f64) -> ClimateSample {
        let (temperature, humidity) = sea_level_climate(seed, self.scale, x, z);
        let variety = variety_at(seed, self.scale, x, z);
        let temperature = temperature - self.cooling_per_block * elevation.max(0.0);
        ClimateSample { temperature: temperature.clamp(0.0, 1.0), humidity: humidity.clamp(0.0, 1.0), variety: variety.clamp(0.0, 1.0) }
    }

    /// The biome's index for a column: an ocean biome under any water (sea,
    /// lake or river bed), shore just above the nearest water, otherwise a land
    /// biome, each picked by climate. `ground` is the ground's height above sea
    /// level and `above_water` its height above the nearest water surface.
    /// Where `landform` stands strongly enough, its biomes are picked instead.
    pub fn pick(&self, seed: u64, (x, z): (f64, f64), ground: f64, above_water: f64, under_water: bool, climate: ClimateSample, landform: Option<LandformAt>) -> usize {
        let place = if under_water {
            BiomePlace::Ocean
        } else if above_water <= SHORE_BAND {
            BiomePlace::Shore
        } else {
            BiomePlace::Land
        };
        let dither = 0.5 + 0.5 * fractal_2d(seed, BLEND, x / BLEND_CLUMPS, z / BLEND_CLUMPS, 2);
        let standing = landform.filter(|landform| landform.strength >= 0.3 + 0.4 * dither).map(|landform| landform.index);
        let candidates = |place, landform| Candidates { place, ground, landform };
        standing
            .and_then(|landform| self.blended(candidates(place, Some(landform)), climate, dither))
            .or_else(|| self.blended(candidates(place, None), climate, dither))
            .or_else(|| self.blended(candidates(BiomePlace::Land, None), climate, dither))
            .expect("checked at load: a land biome exists")
    }

    /// The closest biome among the candidates, or near a border the second
    /// closest where `dither` (0 to 1, in clumps) falls under its share.
    fn blended(&self, candidates: Candidates, climate: ClimateSample, dither: f64) -> Option<usize> {
        let distance = |kind: &BiomeKind| climate_distance((kind.temperature, kind.humidity, kind.variety), climate);
        let mut best: Option<(usize, f64)> = None;
        let mut second: Option<(usize, f64)> = None;
        for (index, kind) in self.kinds.iter().enumerate().filter(|(_, kind)| candidates.admit(kind, dither)) {
            let candidate = (index, distance(kind));
            if best.is_none_or(|(_, d)| candidate.1 < d) {
                second = best;
                best = Some(candidate);
            } else if second.is_none_or(|(_, d)| candidate.1 < d) {
                second = Some(candidate);
            }
        }
        let (best, best_distance) = best?;
        let share = second.map_or(0.0, |(_, d)| 0.5 * (1.0 - (d - best_distance) / BLEND_BAND));
        Some(match second {
            Some((other, _)) if dither < share => other,
            _ => best,
        })
    }
}

/// Which biomes may take a column: those of its place and landform whose `above` its ground reaches.
#[derive(Clone, Copy)]
struct Candidates {
    place: BiomePlace,
    ground: f64,
    landform: Option<usize>,
}

impl Candidates {
    fn admit(&self, kind: &BiomeKind, dither: f64) -> bool {
        kind.place == self.place && kind.landform == self.landform && self.ground.max(0.0) + ABOVE_BLEND * dither >= kind.above
    }
}

/// How far a biome's climate (`temperature`, `humidity`, `variety`) is from a place's.
pub fn climate_distance((temperature, humidity, variety): (f64, f64, f64), climate: ClimateSample) -> f64 {
    let variety = VARIETY_WEIGHT * (variety - climate.variety);
    ((temperature - climate.temperature).powi(2) + (humidity - climate.humidity).powi(2) + variety * variety).sqrt()
}

/// The variety map at a column, about 0 to 1 but not clamped yet.
pub fn variety_at(seed: u64, scale: f64, x: f64, z: f64) -> f64 {
    0.5 + VARIETY_SPREAD * fractal_2d(seed, VARIETY, x / (scale * VARIETY_SCALE), z / (scale * VARIETY_SCALE), 3)
}

/// Temperature and humidity at sea level (before the cold of height), about 0
/// to 1 but not clamped yet, so cooling starts from the true value.
pub fn sea_level_climate(seed: u64, scale: f64, x: f64, z: f64) -> (f64, f64) {
    let jitter = CLIMATE_JITTER * fractal_2d(seed, JITTER, x / 40.0, z / 40.0, 2);
    let field = |stream: u64| 0.5 + CLIMATE_SPREAD * fractal_2d(seed, stream, x / scale, z / scale, 4) + jitter;
    (field(TEMPERATURE), field(HUMIDITY))
}
