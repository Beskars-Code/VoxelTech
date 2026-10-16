use serde::Deserialize;

use crate::Content;
use crate::content_id::ContentId;
use crate::world::check::require;

/// Ranges the local weather must fall in for a weather type or effect. A missing
/// range allows anything. Weather fades in over a short margin inside each edge,
/// so it grows and fades instead of switching on.
#[derive(Clone, Default, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Conditions {
    /// How deep inside a storm the place is: -2 far from any storm, 0 where
    /// rain or snow starts, 1 in the storm's core.
    #[serde(default)]
    pub storm: Option<[f32; 2]>,
    /// Wind speed in km/h: the place's own wind plus the operator's offset,
    /// before any weather's wind factor.
    #[serde(default)]
    pub wind: Option<[f32; 2]>,
    /// The place's temperature, from 0 (frozen) to 1 (hot).
    #[serde(default)]
    pub temperature: Option<[f32; 2]>,
    /// The place's humidity, from 0 (dry) to 1 (wet).
    #[serde(default)]
    pub humidity: Option<[f32; 2]>,
    /// Biome IDs it is limited to, such as sandy biomes for a sandstorm.
    #[serde(default)]
    pub biomes: Option<Vec<ContentId>>,
}

impl Conditions {
    pub fn is_empty(&self) -> bool {
        self.storm.is_none() && self.wind.is_none() && self.temperature.is_none() && self.humidity.is_none() && self.biomes.is_none()
    }
}

pub(crate) fn check_conditions(conditions: &Conditions, content: &Content) -> Result<(), String> {
    let ranges = [("storm", conditions.storm), ("wind", conditions.wind), ("temperature", conditions.temperature), ("humidity", conditions.humidity)];
    for (name, range) in ranges {
        let Some([low, high]) = range else { continue };
        require(low.is_finite() && high.is_finite() && low <= high, &format!("'when.{name}' must be [low, high] with low <= high"))?;
    }
    for id in conditions.biomes.iter().flatten() {
        require(content.biome(id.as_str()).is_some(), &format!("'when.biomes': there is no biome '{id}'"))?;
    }
    Ok(())
}
