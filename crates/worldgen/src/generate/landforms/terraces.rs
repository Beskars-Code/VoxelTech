//! Terraces: the ground rises inside the region and is cut into flat steps,
//! like mesas and stepped valleys. Each step stays flat for most of its height
//! range, then climbs to the next; where the land rises fast, the climb is a wall.

use content::TerraceShape;

use super::{LandformKind, Region};
use crate::generate::noise::smoothstep;

/// The flattest a step can be, so its climb never becomes a zero-width jump.
const MOST_FLAT: f64 = 0.95;

pub struct Terraces {
    lift: f64,
    step: f64,
    flat: f64,
}

impl Terraces {
    pub fn new(shape: &TerraceShape) -> Self {
        Self { lift: f64::from(shape.lift), step: f64::from(shape.step), flat: f64::from(shape.flat).min(MOST_FLAT) }
    }
}

impl LandformKind for Terraces {
    fn shape(&self, _seed: u64, _stream: u64, _at: (f64, f64), ground: f64, strength: f64, _region: &Region) -> f64 {
        if ground <= 0.0 {
            return ground;
        }
        let lifted = ground + self.lift * strength;
        let steps = lifted / self.step;
        let floor = steps.floor();
        let terraced = (floor + smoothstep(self.flat, 1.0, steps - floor)) * self.step;
        lifted + (terraced - lifted) * strength
    }
}
