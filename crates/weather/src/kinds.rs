//! A world's weather types, precipitation kinds and effects, resolved from the
//! definitions into indexes, and how layered weather types blend into one sample.

use content::{BiomeWeather, Content, ContentId, MOST_PRECIPITATION_KINDS, Rgb, WorldWeather};

use crate::Sample;
use crate::conditions::{Local, When, weight};

/// One of the world's weather types.
pub struct WeatherTypeInfo {
    pub id: String,
    pub name: String,
    when: When,
    clouds: f32,
    darkness: f32,
    fog: f32,
    fog_color: [f32; 3],
    wind: f32,
    gusts: f32,
    /// Index into the world's precipitation kinds, and how heavily it falls.
    fall: Option<(usize, f32)>,
}

/// One precipitation kind, as the game draws it. Lengths in blocks, speeds in blocks per second.
pub struct PrecipitationInfo {
    pub id: String,
    pub name: String,
    /// sRGB from 0 to 1.
    pub color: [f32; 3],
    pub opacity: f32,
    pub width: f32,
    pub length: f32,
    pub fall_speed: f32,
    pub flutter: f32,
    pub wind_follow: f32,
    /// Particles per 1000 cubic blocks at full strength.
    pub density: f32,
    pub wets: bool,
}

/// One of the world's weather effects.
pub struct EffectInfo {
    pub id: String,
    pub name: String,
    /// How far from the player it can happen, in blocks.
    pub reach: f32,
    /// The kind's name (`lightning`, `roll`), which picks the game code that draws it.
    pub kind: String,
    /// The kind's settings as JSON text, for that game code.
    pub settings: String,
    pub(crate) when: When,
    /// Indexes of the weather types it needs; empty for any weather.
    pub(crate) during: Vec<usize>,
    pub(crate) per_minute: f32,
}

pub(crate) struct Kinds {
    pub types: Vec<WeatherTypeInfo>,
    pub precipitations: Vec<PrecipitationInfo>,
    pub effects: Vec<EffectInfo>,
}

/// Every ID here was checked when the definitions loaded.
const CHECKED: &str = "checked at load";

impl Kinds {
    pub fn new(content: &Content, world_biomes: &[ContentId], settings: &WorldWeather) -> Self {
        let mut precipitations = Vec::new();
        let types = settings.types.iter().map(|id| type_info(content, id, world_biomes, &mut precipitations)).collect();
        let effects = settings.effects.iter().map(|id| effect_info(content, id, world_biomes, &settings.types)).collect();
        Self { types, precipitations, effects }
    }

    /// How much of each weather type is present, by index; the shares add up to 1.
    /// Forced weather covers everything.
    pub fn shares(&self, local: &Local, forced: Option<usize>) -> Vec<f32> {
        let mut shares = vec![0.0; self.types.len()];
        let mut uncovered = 1.0;
        for (index, kind) in self.types.iter().enumerate().rev() {
            let strength = match forced {
                Some(forced) => f32::from(u8::from(index == forced || index == 0)),
                None if index == 0 => 1.0,
                None => weight(&kind.when, local),
            };
            shares[index] = strength * uncovered;
            uncovered *= 1.0 - strength;
        }
        shares
    }

    /// The weather types blended by their shares, with precipitation scaled by
    /// `heaviness`. Returns the sample (wind still zero) and the blended wind factor.
    pub fn blend(&self, shares: &[f32], heaviness: f32) -> (Sample, f32) {
        let mut sample = Sample {
            weather: 0,
            clouds: 0.0,
            darkness: 0.0,
            fog: 0.0,
            fog_color: [0.0; 3],
            wind: [0.0; 2],
            gusts: 0.0,
            precipitation: [0.0; MOST_PRECIPITATION_KINDS],
            wetness: 0.0,
            precipitation_value: 0.0,
        };
        let mut wind = 0.0;
        for (index, (kind, &share)) in self.types.iter().zip(shares).enumerate() {
            if share > shares[sample.weather] {
                sample.weather = index;
            }
            sample.clouds += share * kind.clouds;
            sample.darkness += share * kind.darkness;
            sample.fog += share * kind.fog;
            for (channel, value) in sample.fog_color.iter_mut().zip(kind.fog_color) {
                *channel += share * value;
            }
            sample.gusts += share * kind.gusts;
            wind += share * kind.wind;
            if let Some((fall, amount)) = kind.fall {
                sample.precipitation[fall] += share * amount * heaviness;
            }
        }
        self.finish_precipitation(&mut sample);
        (sample, wind)
    }

    /// Caps each precipitation at full strength, and sets how wet the ground gets from those that wet it.
    fn finish_precipitation(&self, sample: &mut Sample) {
        for (amount, info) in sample.precipitation.iter_mut().zip(&self.precipitations) {
            *amount = amount.min(1.0);
            sample.wetness += if info.wets { *amount } else { 0.0 };
        }
        sample.wetness = sample.wetness.min(1.0);
    }
}

fn type_info(content: &Content, id: &ContentId, world_biomes: &[ContentId], precipitations: &mut Vec<PrecipitationInfo>) -> WeatherTypeInfo {
    let weather = content.weather_type(id.as_str()).expect(CHECKED);
    WeatherTypeInfo {
        id: id.to_string(),
        name: weather.name.clone(),
        when: When::new(&weather.when, world_biomes),
        clouds: weather.clouds,
        darkness: weather.darkness,
        fog: weather.fog,
        fog_color: unit_rgb(weather.fog_rgb()),
        wind: weather.wind,
        gusts: weather.gusts,
        fall: weather.precipitation.as_ref().map(|fall| (precipitation_index(precipitations, content, &fall.kind), fall.amount)),
    }
}

/// The index of a precipitation kind among the world's, adding it on first use.
fn precipitation_index(precipitations: &mut Vec<PrecipitationInfo>, content: &Content, id: &ContentId) -> usize {
    if let Some(index) = precipitations.iter().position(|info| info.id == id.as_str()) {
        return index;
    }
    let fall = content.precipitation(id.as_str()).expect(CHECKED);
    precipitations.push(PrecipitationInfo {
        id: id.to_string(),
        name: fall.name.clone(),
        color: unit_rgb(fall.rgb()),
        opacity: fall.opacity,
        width: fall.size[0],
        length: fall.size[1],
        fall_speed: fall.fall_speed,
        flutter: fall.flutter,
        wind_follow: fall.wind_follow,
        density: fall.density,
        wets: fall.wets,
    });
    precipitations.len() - 1
}

fn effect_info(content: &Content, id: &ContentId, world_biomes: &[ContentId], types: &[ContentId]) -> EffectInfo {
    let effect = content.weather_effect(id.as_str()).expect(CHECKED);
    let during = effect.during.iter().map(|needed| types.iter().position(|kind| kind == needed).expect(CHECKED)).collect();
    let (kind, settings) = effect.kind.name_and_settings();
    EffectInfo {
        id: id.to_string(),
        name: effect.name.clone(),
        reach: effect.reach,
        kind,
        settings,
        when: When::new(&effect.when, world_biomes),
        during,
        per_minute: effect.per_minute,
    }
}

/// Adds a biome's haze to the weather's fog: the thicknesses add up (to 1 at most),
/// and the haze's color takes its share of the thickness, so a desert's dust tints
/// clear air but a storm's own fog still wins in a storm.
pub(crate) fn add_haze(sample: &mut Sample, biome: &BiomeWeather) {
    let Some(color) = biome.fog_rgb().filter(|_| biome.fog > 0.0) else { return };
    let thickness = sample.fog + biome.fog;
    let share = biome.fog / thickness;
    for (channel, haze) in sample.fog_color.iter_mut().zip(unit_rgb(color)) {
        *channel += (haze - *channel) * share;
    }
    sample.fog = thickness.min(1.0);
}

fn unit_rgb(rgb: Rgb) -> [f32; 3] {
    rgb.map(|channel| f32::from(channel) / 255.0)
}
