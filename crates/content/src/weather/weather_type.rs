use serde::Deserialize;

use super::conditions::{Conditions, check_conditions};
use crate::Content;
use crate::content_id::ContentId;
use crate::model::{Rgb, parse_hex};
use crate::world::check::{check_chance, require};

/// A kind of weather (clear, rain, sandstorm): how the sky, fog, wind and
/// falling particles look while it lasts, and where it happens (`when`). A
/// world lists its weather types from the base weather up; each later type
/// covers the earlier ones as far as its conditions hold.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct WeatherType {
    pub id: ContentId,
    pub name: String,
    /// Where and when it happens. The base weather (first in a world's list) has none.
    #[serde(default)]
    pub when: Conditions,
    /// Cloud cover, from 0 (clear sky) to 1 (overcast).
    pub clouds: f32,
    /// How much the clouds darken the sky and sunlight, from 0 to 1 (a storm).
    pub darkness: f32,
    /// Fog thickness, from 0 (none) to 1 (a few blocks of sight).
    pub fog: f32,
    /// Fog color as `#rrggbb`.
    pub fog_color: String,
    /// Factor on the place's wind speed (1 keeps it).
    pub wind: f32,
    /// How gusty the wind is, from 0 (steady) to 1.
    pub gusts: f32,
    /// What falls from the sky, if anything.
    #[serde(default)]
    pub precipitation: Option<WeatherFall>,
    /// The icon screens show for it, such as a sun for clear weather.
    #[serde(default)]
    pub icon: Option<ContentId>,
}

/// The precipitation a weather type brings.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct WeatherFall {
    /// Precipitation ID, such as `voxeltech:rain`.
    pub kind: ContentId,
    /// How heavy it falls, from 0 to 1.
    pub amount: f32,
}

impl WeatherType {
    /// The fog color, checked at load.
    pub fn fog_rgb(&self) -> Rgb {
        parse_hex(&self.fog_color).expect("checked at load")
    }
}

pub(crate) fn parse_weather_type(text: &str, content: &Content) -> Result<WeatherType, String> {
    let weather: WeatherType = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!weather.name.trim().is_empty(), "'name' must not be empty")?;
    check_conditions(&weather.when, content)?;
    check_chance("clouds", weather.clouds)?;
    check_chance("darkness", weather.darkness)?;
    check_chance("fog", weather.fog)?;
    require(parse_hex(&weather.fog_color).is_some(), "'fog_color' must be a '#rrggbb' color")?;
    require((0.0..=10.0).contains(&weather.wind), "'wind' must be a factor from 0 to 10")?;
    check_chance("gusts", weather.gusts)?;
    if let Some(fall) = &weather.precipitation {
        require(content.precipitation(fall.kind.as_str()).is_some(), &format!("'precipitation.kind': there is no precipitation '{}'", fall.kind))?;
        check_chance("precipitation.amount", fall.amount)?;
    }
    if let Some(icon) = &weather.icon {
        require(content.icon(icon.as_str()).is_some(), &format!("'icon': there is no icon '{icon}'"))?;
    }
    Ok(weather)
}
