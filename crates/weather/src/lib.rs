//! The weather at any place and time, as a pure function of the world's seed,
//! the position, UTC time and the server's weather rows (`Overrides`), so every
//! player computes the same weather without the server sending any.
//!
//! - Each place has a lasting character ([`Place`]): its biome's factors times
//!   a wind map and a precipitation map, so one desert is windy and the next calm.
//! - Storm systems are a noise field drifting with the prevailing wind. A
//!   place gets rain or snow when a storm passes and its precipitation value
//!   (about the share of time it rains there) lets it.
//! - Weather types are layered from the base weather up; each covers the ones
//!   before it as far as its conditions hold, so weather grows and fades.
//! - Effects (lightning, tumbleweeds) happen at places and times picked by the
//!   same rolls on every machine ([`WeatherPlan::events`]).

mod conditions;
mod effects;
mod fields;
mod kinds;
mod place;

use content::{Content, MOST_PRECIPITATION_KINDS, WorldType};
use worldgen::generate::Palette;

use conditions::Local;
pub use effects::Event;
use fields::Fields;
pub use kinds::{EffectInfo, PrecipitationInfo, WeatherTypeInfo};
use kinds::Kinds;
pub use place::Place;
use place::PlacePlan;

/// Everything needed for one world's weather.
pub struct WeatherPlan {
    seed: u64,
    sea_level: f64,
    places: PlacePlan,
    fields: Fields,
    kinds: Kinds,
}

/// What the server's weather rows say: an operator's forced weather and offsets.
#[derive(Clone, Copy, Default)]
pub struct Overrides {
    pub forced: Option<Forced>,
    /// Added to every place's wind, in km/h.
    pub wind: f32,
    /// Added to every place's precipitation value (0 to 100).
    pub precipitation: f32,
}

/// Weather an operator forced on the whole world, ignoring climate.
#[derive(Clone, Copy)]
pub struct Forced {
    /// Index into [`WeatherPlan::types`].
    pub weather: usize,
    /// UTC seconds when natural weather comes back.
    pub until: f64,
}

/// The weather at one place and time.
#[derive(Clone, Copy, Debug)]
pub struct Sample {
    /// The weather type covering most of it, as an index into [`WeatherPlan::types`].
    pub weather: usize,
    /// Cloud cover, darkness and fog, each from 0 to 1.
    pub clouds: f32,
    pub darkness: f32,
    pub fog: f32,
    /// Fog color, sRGB from 0 to 1.
    pub fog_color: [f32; 3],
    /// Wind velocity in km/h along x (east) and z (south).
    pub wind: [f32; 2],
    /// How gusty the wind is, from 0 to 1.
    pub gusts: f32,
    /// How heavily each of the world's precipitation kinds falls, from 0 to 1,
    /// by index into [`WeatherPlan::precipitations`].
    pub precipitation: [f32; MOST_PRECIPITATION_KINDS],
    /// How wet the ground gets, from 0 to 1.
    pub wetness: f32,
    /// The place's precipitation value with the operator's offset, 0 to 100.
    pub precipitation_value: f32,
}

/// Seconds since the Unix epoch, as the game and server agree on time.
pub type Utc = f64;

/// What decides the weather at a place and time.
struct Here {
    /// The values conditions are checked against.
    local: Local,
    /// The place's wind in this spell, in km/h, before the offset and any weather's factor.
    lasting_wind: f32,
    /// The forced weather, while it lasts.
    forced: Option<usize>,
    /// The place's precipitation value with the offset, 0 to 100.
    precipitation_value: f32,
}

/// Storm depth past which precipitation is fully storm-driven.
const STORM_EDGE: f32 = 0.15;

/// How heavily natural precipitation falls, as a factor on its weather type's amount.
/// Inside a storm (depth 0 and up), rain and snow fall harder deeper in and in
/// wetter places; away from storms (dust) the type's own amount holds. It blends
/// over the storm's edge, so it never jumps.
fn heaviness(storm: f32, precipitation_value: f32) -> f32 {
    let stormy = (0.4 + 0.6 * storm.clamp(0.0, 1.0)) * (0.55 + precipitation_value / 80.0).clamp(0.6, 1.25);
    let inside = ((storm + STORM_EDGE) / STORM_EDGE).clamp(0.0, 1.0);
    1.0 + (stormy - 1.0) * inside
}

impl WeatherPlan {
    /// The plan for a world, or `None` when its type has no weather.
    pub fn new(content: &Content, world_type: &WorldType, seed: u64, palette: &Palette) -> Result<Option<Self>, String> {
        let Some(settings) = &world_type.weather else { return Ok(None) };
        Ok(Some(Self {
            seed,
            sea_level: f64::from(world_type.sea_level),
            places: PlacePlan::new(content, world_type, settings, seed, palette)?,
            fields: Fields::new(settings, seed),
            kinds: Kinds::new(content, &world_type.biomes, settings),
        }))
    }

    /// The world's weather types, from the base weather up.
    pub fn types(&self) -> &[WeatherTypeInfo] {
        &self.kinds.types
    }

    /// The precipitation kinds the world's weather types use.
    pub fn precipitations(&self) -> &[PrecipitationInfo] {
        &self.kinds.precipitations
    }

    pub fn effects(&self) -> &[EffectInfo] {
        &self.kinds.effects
    }

    pub fn sea_level(&self) -> f64 {
        self.sea_level
    }

    /// The lasting character of the place at `(x, z)`, in blocks. It never
    /// changes, so callers may keep it; it costs far more than [`Self::sample`].
    pub fn place(&self, x: f64, z: f64) -> Place {
        self.places.at(x, z)
    }

    /// The weather at a place (from [`Self::place`] at the same `x, z`) and time.
    pub fn sample(&self, place: &Place, x: f64, z: f64, time: Utc, overrides: &Overrides) -> Sample {
        let here = self.here(place, x, z, time, overrides);
        let shares = self.kinds.shares(&here.local, here.forced);
        let heaviness = if here.forced.is_some() { 1.0 } else { heaviness(here.local.storm, here.precipitation_value) };
        let (mut sample, wind_factor) = self.kinds.blend(&shares, heaviness);
        kinds::add_haze(&mut sample, self.places.biome(place.biome));
        let speed = (here.lasting_wind * wind_factor + overrides.wind).max(0.0);
        let direction = self.fields.direction(x, z, time);
        sample.wind = [direction[0] * speed, direction[1] * speed];
        sample.precipitation_value = here.precipitation_value;
        sample
    }

    /// What decides the weather at a place and time.
    fn here(&self, place: &Place, x: f64, z: f64, time: Utc, overrides: &Overrides) -> Here {
        let precipitation_value = (place.precipitation + overrides.precipitation).clamp(0.0, 100.0);
        let storm = self.fields.storm(x, z, time, precipitation_value / 100.0);
        let lasting_wind = place.wind * self.fields.spell(x, z, time);
        let local = Local { biome: place.biome, storm, wind: (lasting_wind + overrides.wind).max(0.0), temperature: place.temperature, humidity: place.humidity };
        let forced = overrides.forced.filter(|forced| time < forced.until && forced.weather < self.kinds.types.len()).map(|forced| forced.weather);
        Here { local, lasting_wind, forced, precipitation_value }
    }

    /// Effects that start at times in `[from, to)` within reach of `(x, z)`.
    /// Every machine gets the same events for the same window.
    pub fn events(&self, x: f64, z: f64, from: Utc, to: Utc, overrides: &Overrides) -> Vec<Event> {
        effects::events(self, x, z, from, to, overrides)
    }
}
