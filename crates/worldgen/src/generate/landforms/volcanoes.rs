//! Volcanoes: lone cones with a crater, at most one in each square of the
//! grid. Whether a cone stands is decided at its center, so a cone is never cut
//! in half by its region's edge; its biome covers the cone itself. A cone
//! stands alone, on top of whatever other landform is there (a mesa).

use content::VolcanoShape;

use super::{LandformKind, Region, span, standing_sites};
use crate::generate::noise::smoothstep;

/// How concave the flanks are: higher is steeper near the top.
const FLANK: f64 = 1.6;
/// The crater floor's height, as a share of the rim's.
const CRATER_FLOOR: f64 = 0.55;

pub struct Volcanoes {
    spacing: f64,
    radius: [u32; 2],
    height: [u32; 2],
    crater: f64,
}

impl Volcanoes {
    pub fn new(shape: &VolcanoShape) -> Self {
        Self { spacing: f64::from(shape.spacing), radius: shape.radius, height: shape.height, crater: f64::from(shape.crater) }
    }

    /// A cone's height above its foot, `distance` blocks from its center.
    fn cone(&self, height: f64, radius: f64, distance: f64) -> f64 {
        let flank = |distance: f64| height * (1.0 - distance / radius).max(0.0).powf(FLANK);
        let crater = self.crater * radius;
        if distance >= crater {
            return flank(distance);
        }
        let rim = flank(crater);
        rim * (CRATER_FLOOR + (1.0 - CRATER_FLOOR) * (distance / crater).powi(3))
    }
}

impl LandformKind for Volcanoes {
    fn stands_alone(&self) -> bool {
        true
    }

    /// The tallest cone over the column, eased in at its foot; a cone holds
    /// its columns for its biome, all but the outer foot.
    fn on_top(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, region: &Region) -> (f64, f64) {
        let (mut rise, mut claim) = (0.0_f64, 0.0_f64);
        for site in standing_sites(seed, stream, at, self.spacing, self.radius, 0.0, region) {
            let foot = smoothstep(site.radius, site.radius * 0.8, site.distance);
            rise = rise.max(self.cone(span(site.roll, self.height), site.radius, site.distance) * foot);
            claim = claim.max(foot);
        }
        (ground + rise, claim)
    }
}
