//! Climate and biomes: temperature and humidity maps (colder higher up), and
//! the biome that fits each place best. Near a border, places take one of the
//! two closest biomes in small clumps, so biomes blend instead of meeting in a line.

use content::{BiomePlace, Climate, Content, ContentId, Rgb};

use super::cover::CoverKind;
use super::features::LayerKind;
use super::noise::fractal_2d;
use super::palette::Palette;

const TEMPERATURE: u64 = 300;
const HUMIDITY: u64 = 320;
const JITTER: u64 = 340;
const BLEND: u64 = 360;

/// How far temperature and humidity swing from the middle (0.5); wide enough that hot and cold both cover real ground.
const CLIMATE_SPREAD: f64 = 1.1;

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
    pub surface: u16,
    pub soil: u16,
    pub soil_depth: [u32; 2],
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
}

impl BiomePlan {
    pub fn new(ids: &[ContentId], climate: &Climate, content: &Content, palette: &Palette) -> Result<Self, String> {
        let mut kinds = Vec::new();
        for id in ids {
            let biome = content.biome(id.as_str()).ok_or_else(|| format!("no biome '{id}'"))?;
            let features = biome.features.iter().map(|layer| LayerKind::new(layer, content, palette)).collect::<Result<_, _>>()?;
            let cover = biome.ground_cover.iter().map(|cover| CoverKind::new(cover, palette)).collect::<Result<_, _>>()?;
            kinds.push(BiomeKind {
                name: biome.name.clone(),
                map_color: biome.map_rgb(),
                place: biome.place,
                temperature: f64::from(biome.temperature),
                humidity: f64::from(biome.humidity),
                surface: palette.number(&biome.surface)?,
                soil: palette.number(&biome.soil)?,
                soil_depth: biome.soil_depth,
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
        let jitter = 0.04 * fractal_2d(seed, JITTER, x / 40.0, z / 40.0, 2);
        let field = |stream: u64| 0.5 + CLIMATE_SPREAD * fractal_2d(seed, stream, x / self.scale, z / self.scale, 4) + jitter;
        let temperature = field(TEMPERATURE) - self.cooling_per_block * elevation.max(0.0);
        ClimateSample { temperature: temperature.clamp(0.0, 1.0), humidity: field(HUMIDITY).clamp(0.0, 1.0) }
    }

    /// The biome's index for a column: an ocean biome under any water (sea,
    /// lake or river bed), shore just above the nearest water, otherwise a land
    /// biome, each picked by climate. `ground` is the ground's height above sea
    /// level and `above_water` its height above the nearest water surface.
    pub fn pick(&self, seed: u64, (x, z): (f64, f64), ground: f64, above_water: f64, under_water: bool, climate: ClimateSample) -> usize {
        let place = if under_water {
            BiomePlace::Ocean
        } else if above_water <= SHORE_BAND {
            BiomePlace::Shore
        } else {
            BiomePlace::Land
        };
        let dither = 0.5 + 0.5 * fractal_2d(seed, BLEND, x / BLEND_CLUMPS, z / BLEND_CLUMPS, 2);
        self.blended(place, ground, climate, dither)
            .or_else(|| self.blended(BiomePlace::Land, ground, climate, dither))
            .expect("checked at load: a land biome exists")
    }

    /// The closest biome for the place and height, or near a border the second
    /// closest where `dither` (0 to 1, in clumps) falls under its share.
    fn blended(&self, place: BiomePlace, ground: f64, climate: ClimateSample, dither: f64) -> Option<usize> {
        let distance = |kind: &BiomeKind| ((kind.temperature - climate.temperature).powi(2) + (kind.humidity - climate.humidity).powi(2)).sqrt();
        let mut best: Option<(usize, f64)> = None;
        let mut second: Option<(usize, f64)> = None;
        for (index, kind) in self.kinds.iter().enumerate().filter(|(_, kind)| kind.place == place && ground.max(0.0) + ABOVE_BLEND * dither >= kind.above) {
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
