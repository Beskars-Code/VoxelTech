use serde::Deserialize;

use crate::world::check::require;

/// Maximum particle multipliers when a source's influence reaches one.
#[derive(Clone, Copy, Debug, Deserialize)]
#[serde(default, deny_unknown_fields)]
pub struct EmitterResponse {
    pub rate: f32,
    pub size: f32,
    pub velocity: f32,
}

impl Default for EmitterResponse {
    fn default() -> Self {
        Self { rate: 1.0, size: 1.0, velocity: 1.0 }
    }
}

impl EmitterResponse {
    pub(crate) fn check(self) -> Result<Self, String> {
        for (name, value, maximum) in [("rate", self.rate, 16.0), ("size", self.size, 8.0), ("velocity", self.velocity, 4.0)] {
            require(value.is_finite() && (1.0..=maximum).contains(&value), &format!("'response.{name}' must be from 1 to {maximum}"))?;
        }
        Ok(self)
    }

    /// Rate, size and birth velocity; zero influence preserves the emitter exactly.
    pub fn scales(self, influence: f32) -> [f32; 3] {
        let influence = if influence.is_finite() { influence.clamp(0.0, 1.0) } else { 0.0 };
        [self.rate, self.size, self.velocity].map(|maximum| 1.0 + (maximum - 1.0) * influence)
    }
}
