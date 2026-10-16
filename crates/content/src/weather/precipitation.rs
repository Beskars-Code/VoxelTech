use serde::Deserialize;

use crate::content_id::ContentId;
use crate::model::{Rgb, parse_hex};
use crate::world::check::{check_chance, require};

/// Something that falls from the sky (rain, snow, dust), drawn as many small
/// streaks or flakes around the player.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Precipitation {
    pub id: ContentId,
    pub name: String,
    /// Particle color as `#rrggbb`.
    pub color: String,
    /// How solid one particle looks, from 0 (invisible) to 1.
    pub opacity: f32,
    /// `[width, length]` of one particle in blocks; the length lies along its motion.
    pub size: [f32; 2],
    /// Falling speed in blocks per second.
    pub fall_speed: f32,
    /// How far particles drift from side to side while falling, in blocks (snowflakes).
    #[serde(default)]
    pub flutter: f32,
    /// Share of the wind's speed the particles move with, from 0 (straight down) to 1.
    pub wind_follow: f32,
    /// Particles per 1000 cubic blocks at full strength.
    pub density: f32,
    /// Whether it wets the ground: darker, shinier ground while it falls.
    #[serde(default)]
    pub wets: bool,
}

impl Precipitation {
    /// The particle color, checked at load.
    pub fn rgb(&self) -> Rgb {
        parse_hex(&self.color).expect("checked at load")
    }
}

pub(crate) fn parse_precipitation(text: &str) -> Result<Precipitation, String> {
    let fall: Precipitation = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!fall.name.trim().is_empty(), "'name' must not be empty")?;
    require(parse_hex(&fall.color).is_some(), "'color' must be a '#rrggbb' color")?;
    check_chance("opacity", fall.opacity)?;
    let [width, length] = fall.size;
    require(width > 0.0 && width <= 4.0 && length > 0.0 && length <= 4.0, "'size' must be [width, length], each above 0 and at most 4 blocks")?;
    require((0.0..=100.0).contains(&fall.fall_speed), "'fall_speed' must be from 0 to 100 blocks per second")?;
    require((0.0..=4.0).contains(&fall.flutter), "'flutter' must be from 0 to 4 blocks")?;
    check_chance("wind_follow", fall.wind_follow)?;
    require(fall.density > 0.0 && fall.density <= 500.0, "'density' must be above 0 and at most 500 particles per 1000 cubic blocks")?;
    Ok(fall)
}
