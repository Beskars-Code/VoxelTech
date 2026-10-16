//! Weather definitions: what can fall from the sky (`definitions/precipitation/`),
//! weather types (`definitions/weather/`), weather effects such as lightning or
//! tumbleweeds (`definitions/weather_effects/`), each world's weather settings and
//! each biome's weather factors. The `weather` crate turns them into the weather
//! at a place and time. A new kind of weather or effect on a new world is a new
//! file; only a new effect *kind* (how it moves and draws) needs code.

mod conditions;
mod effect;
mod precipitation;
mod weather_type;
mod world_weather;

pub use conditions::Conditions;
pub(crate) use effect::parse_weather_effect;
pub use effect::{EffectKind, Lightning, Roll, WeatherEffect};
pub(crate) use precipitation::parse_precipitation;
pub use precipitation::Precipitation;
pub(crate) use weather_type::parse_weather_type;
pub use weather_type::{WeatherFall, WeatherType};
pub(crate) use world_weather::{check_biome_weather, check_world_weather};
pub use world_weather::{BiomeWeather, MOST_PRECIPITATION_KINDS, PrecipitationSettings, Storms, WindSettings, WorldWeather};
