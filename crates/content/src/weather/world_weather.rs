use std::collections::BTreeSet;

use serde::Deserialize;

use crate::Content;
use crate::content_id::ContentId;
use crate::model::{Rgb, parse_hex};
use crate::world::check::{check_lengths, require};

/// Most precipitation kinds one world's weather types may use (the game draws each in its own pass).
pub const MOST_PRECIPITATION_KINDS: usize = 8;

/// A world's weather: which weather types and effects it has, and how windy and
/// wet its places are. A world without it always has a clear, still sky.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct WorldWeather {
    /// Weather type IDs from the base weather up. The first has no conditions and
    /// is the weather wherever no later type applies; each later type covers the
    /// earlier ones as far as its conditions hold.
    pub types: Vec<ContentId>,
    /// Weather effect IDs.
    #[serde(default)]
    pub effects: Vec<ContentId>,
    pub wind: WindSettings,
    pub precipitation: PrecipitationSettings,
    pub storms: Storms,
    /// The icon screens show beside the temperature (`definitions/icons/`).
    pub temperature_icon: ContentId,
    /// The icon screens show beside the humidity.
    pub humidity_icon: ContentId,
    /// The icon screens show beside the wind's speed, drawn pointing up: screens turn it to where the wind blows.
    pub wind_icon: ContentId,
}

/// How windy places are. A place's wind is `base` times its biome's wind factor,
/// times the wind map, plus some for height, and it swings between calm and
/// windy spells over hours.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct WindSettings {
    /// Average wind speed in km/h before biome factors and the wind map.
    pub base: f32,
    /// Rough width in blocks of the wind map's windy and calm regions.
    pub map_size: f32,
    /// `[calmest, windiest]` factor the wind map gives.
    pub map_range: [f32; 2],
    /// Extra wind per block above sea level, as a share (0.004 adds 40% at 100 blocks up).
    pub per_block_up: f32,
    /// Rough length in hours of a calm or windy spell.
    pub spell_hours: f32,
}

/// How often places get rain or snow. A place's precipitation value (0 to 100,
/// about the share of time it rains or snows there) is `base` times its biome's
/// precipitation factor times the precipitation map.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PrecipitationSettings {
    /// Precipitation value before biome factors and the precipitation map.
    pub base: f32,
    /// Rough width in blocks of the precipitation map's wet and dry regions.
    pub map_size: f32,
    /// `[driest, wettest]` factor the precipitation map gives.
    pub map_range: [f32; 2],
}

/// Storm systems: patches of bad weather drifting with the prevailing wind.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Storms {
    /// Rough width of a storm system in blocks.
    pub size: f32,
    /// How fast storm systems drift, in blocks per second.
    pub speed: f32,
    /// Rough minutes a storm takes to grow or fade.
    pub change_minutes: f32,
}

/// How a biome changes its places' weather. Both factors are 1 when left out.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct BiomeWeather {
    /// Factor on the world's wind: open plains above 1, sheltered forests below.
    #[serde(default = "one")]
    pub wind: f32,
    /// Factor on the world's precipitation value: 0 for a desert where it never rains.
    #[serde(default = "one")]
    pub precipitation: f32,
    /// The biome's own haze, on the scale of a weather type's `fog` (0 none, 1 a few
    /// blocks of sight), added to the weather's fog: dust over a desert, steam over a jungle.
    #[serde(default)]
    pub fog: f32,
    /// The haze's color as `#rrggbb`; it tints the fog by its share of the thickness.
    #[serde(default)]
    pub fog_color: Option<String>,
}

impl Default for BiomeWeather {
    fn default() -> Self {
        Self { wind: 1.0, precipitation: 1.0, fog: 0.0, fog_color: None }
    }
}

impl BiomeWeather {
    /// The haze's color, checked at load; `None` when the biome adds no haze.
    pub fn fog_rgb(&self) -> Option<Rgb> {
        self.fog_color.as_deref().map(|color| parse_hex(color).expect("checked at load"))
    }
}

fn one() -> f32 {
    1.0
}

pub(crate) fn check_biome_weather(weather: &BiomeWeather) -> Result<(), String> {
    require((0.0..=10.0).contains(&weather.wind), "'weather.wind' must be a factor from 0 to 10")?;
    require((0.0..=10.0).contains(&weather.precipitation), "'weather.precipitation' must be a factor from 0 to 10")?;
    require((0.0..=1.0).contains(&weather.fog), "'weather.fog' must be from 0 to 1")?;
    require(weather.fog == 0.0 || weather.fog_color.is_some(), "'weather.fog' needs a 'weather.fog_color'")?;
    require(weather.fog_color.as_deref().is_none_or(|color| parse_hex(color).is_some()), "'weather.fog_color' must be a '#rrggbb' color")
}

pub(crate) fn check_world_weather(weather: &WorldWeather, content: &Content) -> Result<(), String> {
    check_types(&weather.types, content)?;
    for (field, icon) in [("temperature_icon", &weather.temperature_icon), ("humidity_icon", &weather.humidity_icon), ("wind_icon", &weather.wind_icon)] {
        require(content.icon(icon.as_str()).is_some(), &format!("'weather.{field}': there is no icon '{icon}'"))?;
    }
    let mut seen = BTreeSet::new();
    for id in &weather.effects {
        let effect = content.weather_effect(id.as_str()).ok_or_else(|| format!("'weather.effects': there is no weather effect '{id}'"))?;
        require(seen.insert(id), &format!("'weather.effects' lists '{id}' twice"))?;
        let missing = effect.during.iter().find(|needed| !weather.types.contains(needed));
        require(missing.is_none(), &format!("'weather.effects': '{id}' needs weather '{}', which 'weather.types' does not list", missing.map_or("", |needed| needed.as_str())))?;
    }
    let wind = &weather.wind;
    require((0.0..=500.0).contains(&wind.base), "'weather.wind.base' must be from 0 to 500 km/h")?;
    check_map("weather.wind", wind.map_size, wind.map_range)?;
    require((0.0..=0.1).contains(&wind.per_block_up), "'weather.wind.per_block_up' must be from 0 to 0.1")?;
    require(wind.spell_hours.is_finite() && wind.spell_hours >= 0.1, "'weather.wind.spell_hours' must be at least 0.1")?;
    let fall = &weather.precipitation;
    require((0.0..=100.0).contains(&fall.base), "'weather.precipitation.base' must be from 0 to 100")?;
    check_map("weather.precipitation", fall.map_size, fall.map_range)?;
    let storms = &weather.storms;
    check_lengths("weather.storms.", &[("size", storms.size)], 64.0)?;
    require((0.0..=200.0).contains(&storms.speed), "'weather.storms.speed' must be from 0 to 200 blocks per second")?;
    require(storms.change_minutes.is_finite() && storms.change_minutes >= 1.0, "'weather.storms.change_minutes' must be at least 1")
}

fn check_types(types: &[ContentId], content: &Content) -> Result<(), String> {
    let base = types.first().ok_or("'weather.types' must list at least the base weather")?;
    let mut seen = BTreeSet::new();
    let mut kinds = BTreeSet::new();
    for id in types {
        let weather = content.weather_type(id.as_str()).ok_or_else(|| format!("'weather.types': there is no weather '{id}'"))?;
        require(seen.insert(id), &format!("'weather.types' lists '{id}' twice"))?;
        kinds.extend(weather.precipitation.as_ref().map(|fall| &fall.kind));
    }
    let base_weather = content.weather_type(base.as_str()).expect("checked above");
    require(base_weather.when.is_empty(), &format!("'weather.types': the base weather '{base}' (listed first) must have no 'when'"))?;
    require(
        kinds.len() <= MOST_PRECIPITATION_KINDS,
        &format!("'weather.types' use {} precipitation kinds; a world may use at most {MOST_PRECIPITATION_KINDS}", kinds.len()),
    )
}

fn check_map(group: &str, size: f32, [low, high]: [f32; 2]) -> Result<(), String> {
    require(size.is_finite() && size >= 64.0, &format!("'{group}.map_size' must be at least 64 blocks"))?;
    require((0.0..=10.0).contains(&low) && low <= high && high <= 10.0, &format!("'{group}.map_range' must be [low, high] with 0 <= low <= high <= 10"))
}
