//! A world's day and night (`sky` in `definitions/worlds/*.json`): how long a day lasts, how
//! much of it is daylight, how high the sun climbs, and its moons. Where the sun and moons are
//! at a given moment is worked out in `crates/sky`.

use serde::Deserialize;

use super::check::require;
use crate::Content;
use crate::content_id::ContentId;

/// A world's day and night. Left out of a world, the sun stays where the level puts it and there is no moon.
#[derive(Clone, Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct WorldSky {
    /// Real minutes in one day and night.
    pub day_minutes: f64,
    /// Share of the day the sun is up.
    pub daylight: f64,
    /// How high the sun stands at noon, in degrees above the horizon.
    pub noon_height: f64,
    /// Moons, each going through its phases on its own cycle. A world may have none.
    #[serde(default)]
    pub moons: Vec<Moon>,
    /// The icon screens show beside the time of day (`definitions/icons/`).
    pub clock_icon: ContentId,
}

/// A moon. Where it stands follows its phase, as the real moon's does: full, it rises at
/// sunset and sets at sunrise; new, it crosses the sky with the sun and cannot be seen.
#[derive(Clone, Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Moon {
    pub name: String,
    /// Days from one new moon to the next.
    pub cycle_days: f64,
    /// How wide it looks, in degrees (Earth's moon is about 0.5).
    pub size: f64,
}

pub(crate) fn check_world_sky(sky: &WorldSky, content: &Content) -> Result<(), String> {
    require(content.icon(sky.clock_icon.as_str()).is_some(), &format!("'sky.clock_icon': there is no icon '{}'", sky.clock_icon))?;
    require((1.0..=1440.0).contains(&sky.day_minutes), "'sky.day_minutes' must be from 1 to 1440")?;
    require((0.5..=0.9).contains(&sky.daylight), "'sky.daylight' must be from 0.5 to 0.9")?;
    require((10.0..=90.0).contains(&sky.noon_height), "'sky.noon_height' must be from 10 to 90 degrees")?;
    for moon in &sky.moons {
        require(!moon.name.trim().is_empty(), "a moon's 'name' must not be empty")?;
        require((1.0..=1000.0).contains(&moon.cycle_days), &format!("moon '{}': 'cycle_days' must be from 1 to 1000", moon.name))?;
        require((0.05..=20.0).contains(&moon.size), &format!("moon '{}': 'size' must be from 0.05 to 20 degrees", moon.name))?;
    }
    Ok(())
}
