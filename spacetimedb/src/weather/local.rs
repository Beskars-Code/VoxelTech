//! The weather at a place right now, computed the same way the games compute
//! it, for players who ask (`/weather`).

use ::weather::{Forced, Overrides, WeatherPlan};
use spacetimedb::{ReducerContext, Table};
use worldgen::generate::Palette;

use super::{forced_now, offsets_of};
use crate::block_palette::block_palette;
use crate::definitions::content;
use crate::sky::utc;
use crate::world::{world, world_type_of};

/// The weather at one place, ready to describe.
pub struct LocalWeather {
    /// The weather type covering most of it, such as "Rain".
    pub weather: String,
    /// The heaviest precipitation falling, and how heavily (0 to 1).
    pub falling: Option<(String, f32)>,
    /// Wind speed in km/h, and the compass direction it blows from.
    pub wind: f32,
    pub wind_from: &'static str,
    /// The place's precipitation value (0 to 100) with the operator's offset.
    pub precipitation_value: f32,
}

const COMPASS: [&str; 8] = ["north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"];
/// Below this precipitation strength nothing counts as falling.
const FALLING: f32 = 0.05;

pub fn local_weather(ctx: &ReducerContext, world_id: u32, x: f64, z: f64) -> Result<LocalWeather, String> {
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    let world_type = world_type_of(ctx, world_id)?;
    let palette = Palette::new(ctx.db.block_palette().iter().map(|row| (row.variant, row.number)));
    let plan = WeatherPlan::new(content(), world_type, world.seed, &palette)?.ok_or_else(|| format!("{} has no weather", world_type.name))?;
    let overrides = overrides(ctx, world_id, &plan);
    let place = plan.place(x, z);
    let sample = plan.sample(&place, x, z, utc(ctx.timestamp), &overrides);
    let falling = plan
        .precipitations()
        .iter()
        .zip(sample.precipitation)
        .filter(|&(_, amount)| amount >= FALLING)
        .max_by(|a, b| a.1.total_cmp(&b.1))
        .map(|(info, amount)| (info.name.clone(), amount));
    let [east, south] = sample.wind;
    Ok(LocalWeather {
        weather: plan.types()[sample.weather].name.clone(),
        falling,
        wind: (east * east + south * south).sqrt(),
        wind_from: compass_from(east, south),
        precipitation_value: sample.precipitation_value,
    })
}

/// The server's weather rows for a world, as the weather library reads them.
fn overrides(ctx: &ReducerContext, world_id: u32, plan: &WeatherPlan) -> Overrides {
    let offsets = offsets_of(ctx, world_id);
    let forced = forced_now(ctx, world_id).and_then(|forced| {
        let weather = plan.types().iter().position(|kind| kind.id == forced.weather)?;
        Some(Forced { weather, until: utc(forced.until) })
    });
    Overrides { forced, wind: offsets.wind, precipitation: offsets.precipitation }
}

/// The compass direction wind moving `east` and `south` comes from.
fn compass_from(east: f32, south: f32) -> &'static str {
    let bearing = (-east).atan2(south).to_degrees().rem_euclid(360.0);
    COMPASS[((bearing / 45.0).round() as usize) % COMPASS.len()]
}
