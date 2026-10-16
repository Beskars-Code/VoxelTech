//! Fjords: the land along the coast rises into high walls, and winding
//! channels (the canyons' kind) cut through them below sea level, so the sea
//! runs far inland between cliffs. Stand on a coast region (`place: coast`).
//! The river map sees only the raised land, not the channels.

use content::FjordShape;

use super::canyons::channel_cut;
use super::{LandformKind, Region};
use crate::generate::noise::smoothstep;

/// The land reaches its full lift this many blocks above sea level, so the shore is a wall.
const RISE: f64 = 0.1;

pub struct Fjords {
    lift: f64,
    depth: f64,
    half_width: f64,
    spacing: f64,
}

impl Fjords {
    pub fn new(shape: &FjordShape) -> Self {
        Self { lift: f64::from(shape.lift), depth: f64::from(shape.depth), half_width: f64::from(shape.width) / 2.0, spacing: f64::from(shape.spacing) }
    }
}

impl LandformKind for Fjords {
    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, strength: f64, region: &Region) -> f64 {
        if ground <= 0.0 {
            return ground;
        }
        let lifted = ground + self.lift * strength * smoothstep(0.0, RISE, ground);
        if region.coarse() {
            return lifted;
        }
        // The channel's floor lies `depth` below sea level, eased in with the region's strength.
        let cut = channel_cut(seed, stream, at, self.spacing, self.half_width) * strength;
        lifted + (-self.depth - lifted) * cut
    }
}
