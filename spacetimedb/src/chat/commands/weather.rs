//! `/weather`, `/wind` and `/precipitation`. Anyone may ask what the weather
//! is where they stand; changing it is for operators (cheats).

use spacetimedb::ReducerContext;

use super::{Command, Outcome, caller_place, require_operator, usage};
use crate::definitions::content;
use crate::weather::{WeatherOffset, end_forced_weather, find_weather, force_weather, forced_now, local_weather, offsets_of, set_offsets};
use crate::world::world_type_of;

/// What `require_operator` says operators alone may do here.
const CHANGING: &str = "changing the weather";

pub const WEATHER: Command = Command {
    name: "weather",
    usage: "[preset|auto] [minutes]",
    about: "tells the weather where you stand; a preset forces it everywhere for some minutes (10 by default), auto ends that (cheats)",
    for_operators: false,
    run: weather,
};

pub const WIND: Command = Command {
    name: "wind",
    usage: "[km/h]",
    about: "tells the wind where you stand; a number adds that much wind everywhere, 0 removes it (cheats)",
    for_operators: false,
    run: wind,
};

pub const PRECIPITATION: Command = Command {
    name: "precipitation",
    usage: "[-100 to 100]",
    about: "tells how often it rains or snows where you stand; a number makes it that much more (or less) common everywhere, 0 removes it (cheats)",
    for_operators: false,
    run: precipitation,
};

/// Minutes weather stays forced when the command does not say.
const DEFAULT_MINUTES: u32 = 10;

fn weather(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let Some(word) = arguments.first() else { return describe(ctx) };
    require_operator(ctx, CHANGING)?;
    let (world_id, _, _) = caller_place(ctx)?;
    if matches!(word.to_lowercase().as_str(), "auto" | "natural") {
        return if end_forced_weather(ctx, world_id) { Ok("Natural weather is back".to_string()) } else { Err("the weather is already natural".to_string()) };
    }
    let world_type = world_type_of(ctx, world_id)?;
    let id = find_weather(world_type, word)?;
    let minutes = match arguments.get(1) {
        Some(minutes) => minutes.parse().map_err(|_| usage(WEATHER.name, WEATHER.usage))?,
        None => DEFAULT_MINUTES,
    };
    force_weather(ctx, world_id, id, minutes)?;
    let name = content().weather_type(id).map_or(id, |weather| weather.name.as_str());
    Ok(format!("{name} everywhere for {minutes} minutes (/weather auto ends it)"))
}

fn wind(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let (world_id, x, z) = caller_place(ctx)?;
    let offsets = offsets_of(ctx, world_id);
    let Some(word) = arguments.first() else {
        let here = local_weather(ctx, world_id, x, z)?;
        return Ok(format!("Wind here: {:.0} km/h from the {}{}", here.wind, here.wind_from, offset_note(offsets.wind, " km/h")));
    };
    require_operator(ctx, CHANGING)?;
    let kmh: f32 = word.parse().map_err(|_| usage(WIND.name, WIND.usage))?;
    set_offsets(ctx, WeatherOffset { wind: kmh, ..offsets })?;
    Ok(if kmh == 0.0 { "Every place has its own wind again".to_string() } else { format!("Wind is now {kmh:+} km/h everywhere") })
}

fn precipitation(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let (world_id, x, z) = caller_place(ctx)?;
    let offsets = offsets_of(ctx, world_id);
    let Some(word) = arguments.first() else {
        let here = local_weather(ctx, world_id, x, z)?;
        return Ok(format!("It rains or snows about {:.0}% of the time here{}", here.precipitation_value, offset_note(offsets.precipitation, "")));
    };
    require_operator(ctx, CHANGING)?;
    let points: f32 = word.parse().map_err(|_| usage(PRECIPITATION.name, PRECIPITATION.usage))?;
    set_offsets(ctx, WeatherOffset { precipitation: points, ..offsets })?;
    Ok(if points == 0.0 {
        "Every place has its own precipitation again".to_string()
    } else {
        format!("Precipitation is now {points:+} everywhere")
    })
}

/// The weather where the caller stands, in one or two sentences.
fn describe(ctx: &ReducerContext) -> Outcome {
    let (world_id, x, z) = caller_place(ctx)?;
    let here = local_weather(ctx, world_id, x, z)?;
    let falling = match &here.falling {
        Some((name, amount)) => format!(", {} {}", name.to_lowercase(), strength(*amount)),
        None => String::new(),
    };
    let mut text = format!(
        "{} here{falling}, wind {:.0} km/h from the {}. It rains or snows about {:.0}% of the time here.",
        here.weather, here.wind, here.wind_from, here.precipitation_value
    );
    if let Some(forced) = forced_now(ctx, world_id) {
        let micros_left = forced.until.to_micros_since_unix_epoch() - ctx.timestamp.to_micros_since_unix_epoch();
        let minutes = (micros_left + 59_999_999) / 60_000_000;
        let name = content().weather_type(&forced.weather).map_or(forced.weather.as_str(), |weather| weather.name.as_str());
        text.push_str(&format!(" An operator forced {name} for {minutes} more minutes."));
    }
    Ok(text)
}

fn strength(amount: f32) -> &'static str {
    match amount {
        amount if amount < 0.35 => "light",
        amount if amount < 0.7 => "steady",
        _ => "heavy",
    }
}

/// ", with an operator's +50 km/h everywhere", or nothing without an offset.
fn offset_note(offset: f32, unit: &str) -> String {
    if offset == 0.0 { String::new() } else { format!(", with an operator's {offset:+}{unit} everywhere") }
}

