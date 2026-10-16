//! How strongly a weather type's or effect's conditions hold at a place: 1
//! well inside every range, 0 outside, smooth in a margin just inside each edge.

use content::{Conditions, ContentId};

/// Conditions with their biome IDs turned into the world's biome indexes.
pub(crate) struct When {
    ranges: Conditions,
    /// Whether each of the world's biomes is allowed; `None` allows all.
    biomes: Option<Vec<bool>>,
}

/// The local values conditions are checked against.
pub(crate) struct Local {
    /// Index into the world type's `biomes` list.
    pub biome: usize,
    pub storm: f32,
    /// Wind in km/h before any weather's wind factor, the operator's offset included.
    pub wind: f32,
    pub temperature: f32,
    pub humidity: f32,
}

const STORM_MARGIN: f32 = 0.15;
const WIND_MARGIN: f32 = 6.0;
const TEMPERATURE_MARGIN: f32 = 0.04;
const HUMIDITY_MARGIN: f32 = 0.05;

impl When {
    pub fn new(conditions: &Conditions, world_biomes: &[ContentId]) -> Self {
        let biomes = conditions.biomes.as_ref().map(|allowed| world_biomes.iter().map(|biome| allowed.contains(biome)).collect());
        Self { ranges: conditions.clone(), biomes }
    }
}

pub(crate) fn weight(when: &When, local: &Local) -> f32 {
    let allowed = when.biomes.as_ref().is_none_or(|biomes| biomes.get(local.biome).copied().unwrap_or(false));
    if !allowed {
        return 0.0;
    }
    let ranges = &when.ranges;
    within(ranges.storm, local.storm, STORM_MARGIN)
        * within(ranges.wind, local.wind, WIND_MARGIN)
        * within(ranges.temperature, local.temperature, TEMPERATURE_MARGIN)
        * within(ranges.humidity, local.humidity, HUMIDITY_MARGIN)
}

fn within(range: Option<[f32; 2]>, value: f32, margin: f32) -> f32 {
    let Some([low, high]) = range else { return 1.0 };
    let margin = margin.min((high - low) / 2.0);
    rise(low, low + margin, value) * (1.0 - rise(high - margin, high, value))
}

/// 0 below `start`, 1 above `end`, smooth between.
fn rise(start: f32, end: f32, value: f32) -> f32 {
    if end <= start {
        return if value >= start { 1.0 } else { 0.0 };
    }
    let t = ((value - start) / (end - start)).clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}
