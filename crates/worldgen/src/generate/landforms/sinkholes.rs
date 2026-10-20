//! Sinkholes: round pits with steep walls, the spire fields' towers upside
//! down, at most one in each square of the grid, each as deep as the region's
//! hold at its center (so its floor is level), sunk into whatever landform won
//! its columns, and claiming them for the landform's biome. A pit whose floor reaches below sea level fills with
//! water, a cenote. The river map sees no pits, so they never turn into lakes there.

use content::SinkholeShape;

use super::spires::TowerField;
use super::{LandformKind, Overlay, Region};

pub struct Sinkholes {
    pits: TowerField,
    depth: [u32; 2],
}

impl Sinkholes {
    pub fn new(shape: &SinkholeShape) -> Self {
        Self { pits: TowerField { spacing: f64::from(shape.spacing), chance: f64::from(shape.chance), radius: shape.radius }, depth: shape.depth }
    }
}

impl LandformKind for Sinkholes {
    /// The pits, on land and never in the river map.
    fn on_top(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, region: &Region) -> Overlay {
        if !self.pits.stands_on(ground, region) {
            return Overlay { ground, claim: 0.0, fluid: None };
        }
        let pits = self.pits.held_by(seed, stream, at, self.depth, region);
        Overlay { ground: ground - pits.rise, claim: pits.claim, fluid: None }
    }
}
