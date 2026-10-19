//! The lasting character of a place: how windy and how wet it is on average,
//! from its biome's factors, the wind and precipitation maps, and its height.

use content::{BiomeWeather, Content, PrecipitationSettings, WindSettings, WorldType, WorldWeather};
use worldgen::generate::noise::fractal_2d;
use worldgen::generate::{ClimatePlan, Palette};

const WIND_MAP: u64 = 7100;
const PRECIPITATION_MAP: u64 = 7110;

/// What a place is like, whatever the weather. It never changes.
#[derive(Clone, Copy, Debug, Default)]
pub struct Place {
    /// Index into the world type's `biomes` list.
    pub biome: usize,
    /// From 0 (frozen) to 1 (hot), colder higher up.
    pub temperature: f32,
    /// From 0 (dry) to 1 (wet).
    pub humidity: f32,
    /// Ground height in blocks above sea level, negative under the sea.
    pub elevation: f32,
    /// Average wind in km/h.
    pub wind: f32,
    /// Precipitation value from 0 to 100: about the share of time it rains or snows here.
    pub precipitation: f32,
}

pub(crate) struct PlacePlan {
    seed: u64,
    climate: ClimatePlan,
    biomes: Vec<BiomeWeather>,
    wind: Map,
    wind_base: f64,
    per_block_up: f64,
    precipitation: Map,
    precipitation_base: f64,
}

/// A regional factor map: noise blotches about `size` blocks wide between `low` and `high`.
struct Map {
    stream: u64,
    size: f64,
    low: f64,
    high: f64,
}

impl PlacePlan {
    pub fn new(content: &Content, world_type: &WorldType, settings: &WorldWeather, seed: u64, palette: &Palette) -> Result<Self, String> {
        let biomes = world_type.biomes.iter().map(|id| content.biome(id.as_str()).expect("checked at load").weather.clone()).collect();
        let WindSettings { base, map_size, map_range, per_block_up, .. } = settings.wind;
        let PrecipitationSettings { base: precipitation_base, map_size: precipitation_size, map_range: precipitation_range } = settings.precipitation;
        Ok(Self {
            seed,
            climate: ClimatePlan::new(content, world_type, seed, palette)?,
            biomes,
            wind: Map::new(WIND_MAP, map_size, map_range),
            wind_base: f64::from(base),
            per_block_up: f64::from(per_block_up),
            precipitation: Map::new(PRECIPITATION_MAP, precipitation_size, precipitation_range),
            precipitation_base: f64::from(precipitation_base),
        })
    }

    /// The weather section of the biome at `biome` (an index into the world type's biomes).
    pub fn biome(&self, biome: usize) -> &BiomeWeather {
        &self.biomes[biome]
    }

    pub fn at(&self, x: f64, z: f64) -> Place {
        let point = self.climate.at(x, z);
        let factors = &self.biomes[point.biome];
        let height = 1.0 + self.per_block_up * point.elevation.max(0.0);
        let wind = self.wind_base * f64::from(factors.wind) * self.wind.factor(self.seed, x, z) * height;
        let precipitation = self.precipitation_base * f64::from(factors.precipitation) * self.precipitation.factor(self.seed, x, z);
        Place {
            biome: point.biome,
            temperature: point.climate.temperature as f32,
            humidity: point.climate.humidity as f32,
            elevation: point.elevation as f32,
            wind: wind as f32,
            precipitation: precipitation.clamp(0.0, 100.0) as f32,
        }
    }
}

impl Map {
    fn new(stream: u64, size: f32, [low, high]: [f32; 2]) -> Self {
        Self { stream, size: f64::from(size), low: f64::from(low), high: f64::from(high) }
    }

    fn factor(&self, seed: u64, x: f64, z: f64) -> f64 {
        let share = (0.5 + 0.9 * fractal_2d(seed, self.stream, x / self.size, z / self.size, 3)).clamp(0.0, 1.0);
        self.low + (self.high - self.low) * share
    }
}
