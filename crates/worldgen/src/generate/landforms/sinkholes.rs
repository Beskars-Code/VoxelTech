//! Sinkholes: round pits with steep walls, the spire fields' towers upside
//! down, at most one in each square of the grid, each as deep as the region's
//! hold at its center (so its floor is level) and claiming its own columns for
//! the landform's biome. A pit whose floor reaches below sea level fills with
//! water, a cenote. The river map sees no pits, so they never turn into lakes there.

use content::SinkholeShape;

use super::spires::{TowerField, TowersHere, tallest_tower};
use super::{LandformKind, Region, span};

pub struct Sinkholes {
    pits: TowerField,
    depth: [u32; 2],
}

impl Sinkholes {
    pub fn new(shape: &SinkholeShape) -> Self {
        Self { pits: TowerField { spacing: f64::from(shape.spacing), chance: f64::from(shape.chance), radius: shape.radius }, depth: shape.depth }
    }

    /// Each pit as deep as its roll, times the region's hold at its center.
    fn pits(&self, seed: u64, stream: u64, at: (f64, f64), region: &Region) -> TowersHere {
        tallest_tower(seed, stream, at, &self.pits, |roll, center| {
            let share = region.at(center.0, center.1);
            (span(roll, self.depth) * share, share)
        })
    }
}

impl LandformKind for Sinkholes {
    /// The region's hold, or a pit's own columns, whichever is stronger.
    fn presence(&self, seed: u64, stream: u64, at: (f64, f64), region: &Region) -> f64 {
        if !region.climate_fits() || region.coarse() {
            return 0.0;
        }
        region.here().max(self.pits(seed, stream, at, region).claim)
    }

    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, _strength: f64, region: &Region) -> f64 {
        if ground <= 0.0 || region.coarse() {
            return ground;
        }
        ground - self.pits(seed, stream, at, region).rise
    }
}
