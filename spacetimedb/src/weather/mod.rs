//! What the server knows about the weather: weather an operator forced on a
//! world, and offsets added to every place's wind and precipitation. The
//! weather itself is a pure function of the world's seed, place and time
//! (`crates/weather`), so every game computes it from these rows; the server
//! computes it too when a player asks what the weather is (`local.rs`).

mod local;

use content::{WorldType, WorldWeather};
use spacetimedb::{ReducerContext, Table, TimeDuration, Timestamp};

pub use local::local_weather;

/// Weather an operator forced on a whole world, ignoring climate, until `until`.
#[spacetimedb::table(accessor = forced_weather, public)]
pub struct ForcedWeather {
    #[primary_key]
    pub world_id: u32,
    /// Weather type ID, such as `voxeltech:rain`.
    pub weather: String,
    pub until: Timestamp,
}

/// Offsets an operator added on top of every place's own values in a world.
#[spacetimedb::table(accessor = weather_offset, public)]
pub struct WeatherOffset {
    #[primary_key]
    pub world_id: u32,
    /// km/h added to every place's wind.
    pub wind: f32,
    /// Added to every place's precipitation value (0 to 100).
    pub precipitation: f32,
}

/// The longest an operator can force weather for: a week.
pub const LONGEST_FORCE_MINUTES: u32 = 7 * 24 * 60;
/// Wind offsets go from calming every place down to a hurricane.
pub const WIND_OFFSET_RANGE: (f32, f32) = (-300.0, 300.0);
pub const PRECIPITATION_OFFSET_RANGE: (f32, f32) = (-100.0, 100.0);

/// The world type's weather settings, or why it has none.
pub fn weather_of(world_type: &WorldType) -> Result<&WorldWeather, String> {
    world_type.weather.as_ref().ok_or_else(|| format!("{} has no weather", world_type.name))
}

/// The weather type ID a word names, such as `rain` or `voxeltech:rain`.
pub fn find_weather<'a>(world_type: &'a WorldType, word: &str) -> Result<&'a str, String> {
    let weather = weather_of(world_type)?;
    let word = word.to_lowercase();
    let found = weather.types.iter().find(|id| id.as_str() == word || id.as_str().split_once(':').is_some_and(|(_, name)| name == word));
    found.map(|id| id.as_str()).ok_or_else(|| {
        let names: Vec<&str> = weather.types.iter().map(|id| id.as_str().split_once(':').map_or(id.as_str(), |(_, name)| name)).collect();
        format!("{} has no weather '{word}'; it has {}", world_type.name, names.join(", "))
    })
}

/// Forces a weather type (already found with `find_weather`) on a world for some minutes.
pub fn force_weather(ctx: &ReducerContext, world_id: u32, weather: &str, minutes: u32) -> Result<Timestamp, String> {
    if !(1..=LONGEST_FORCE_MINUTES).contains(&minutes) {
        return Err(format!("weather can be forced for 1 to {LONGEST_FORCE_MINUTES} minutes"));
    }
    let until = ctx.timestamp + TimeDuration::from_micros(i64::from(minutes) * 60_000_000);
    let row = ForcedWeather { world_id, weather: weather.to_string(), until };
    if ctx.db.forced_weather().world_id().find(world_id).is_some() {
        ctx.db.forced_weather().world_id().update(row);
    } else {
        ctx.db.forced_weather().insert(row);
    }
    Ok(until)
}

/// Ends forced weather on a world. Returns false, changing nothing, when none is forced now.
pub fn end_forced_weather(ctx: &ReducerContext, world_id: u32) -> bool {
    if forced_now(ctx, world_id).is_none() {
        return false;
    }
    ctx.db.forced_weather().world_id().delete(world_id);
    true
}

/// The weather forced on a world, if it still lasts.
pub fn forced_now(ctx: &ReducerContext, world_id: u32) -> Option<ForcedWeather> {
    ctx.db.forced_weather().world_id().find(world_id).filter(|forced| forced.until > ctx.timestamp)
}

pub fn offsets_of(ctx: &ReducerContext, world_id: u32) -> WeatherOffset {
    ctx.db.weather_offset().world_id().find(world_id).unwrap_or(WeatherOffset { world_id, wind: 0.0, precipitation: 0.0 })
}

/// Sets the wind offset in km/h, or the precipitation offset, keeping the other.
pub fn set_offsets(ctx: &ReducerContext, offsets: WeatherOffset) -> Result<(), String> {
    let within = |(low, high): (f32, f32), value: f32| value.is_finite() && (low..=high).contains(&value);
    if !within(WIND_OFFSET_RANGE, offsets.wind) {
        return Err(format!("the wind offset goes from {} to {} km/h", WIND_OFFSET_RANGE.0, WIND_OFFSET_RANGE.1));
    }
    if !within(PRECIPITATION_OFFSET_RANGE, offsets.precipitation) {
        return Err(format!("the precipitation offset goes from {} to {}", PRECIPITATION_OFFSET_RANGE.0, PRECIPITATION_OFFSET_RANGE.1));
    }
    if ctx.db.weather_offset().world_id().find(offsets.world_id).is_some() {
        ctx.db.weather_offset().world_id().update(offsets);
    } else {
        ctx.db.weather_offset().insert(offsets);
    }
    Ok(())
}
