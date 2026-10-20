//! Atolls: rings of low islands in shallow seas, broken by a few gaps, around
//! a lagoon of shallow water. The reef slopes steeply from the ring down to
//! the sea floor outside. Like volcanoes, an atoll stands whole wherever its
//! center is in the region, at most one per square of the grid, on top of any
//! other landform. Stand on a sea region (`place: sea`).

use content::{ATOLL_REEF, AtollShape};

use super::{LandformKind, Overlay, Region, Site, standing_sites};
use crate::generate::noise::{fractal_2d, smoothstep};

/// The ring's islands, in blocks above sea level (low enough to be shore).
const ISLAND_TOP: f64 = 2.0;
/// Where the ring dips below the sea, in blocks above sea level (negative).
const GAP_TOP: f64 = -1.5;
/// Gaps open where the ring's noise falls under this.
const GAPS: f64 = -0.15;
/// How many blocks the reef drops per block away from the ring.
const REEF_SLOPE: f64 = 1.5;
/// The atoll's biomes reach this far past the ring, in blocks.
const BIOME_REACH: f64 = 8.0;
/// A stream past the region's own noise, for the ring's gaps.
const RING: u64 = 12;

pub struct Atolls {
    spacing: f64,
    radius: [u32; 2],
    half_ring: f64,
    lagoon_depth: f64,
}

impl Atolls {
    pub fn new(shape: &AtollShape) -> Self {
        Self { spacing: f64::from(shape.spacing), radius: shape.radius, half_ring: f64::from(shape.ring_width) / 2.0, lagoon_depth: f64::from(shape.lagoon_depth) }
    }

    /// The reef's height at a column of one atoll: islands on the ring (with
    /// gaps), sloping down outside, and the lagoon's floor inside.
    fn reef(&self, seed: u64, stream: u64, site: &Site) -> f64 {
        // Noise around the ring, read on a circle so it meets itself, shifted by the atoll's own roll.
        let angle = site.toward.1.atan2(site.toward.0);
        let ring_noise = fractal_2d(seed, stream + RING, angle.cos() * 2.0 + site.roll * 100.0, angle.sin() * 2.0, 2);
        let ring_top = GAP_TOP + (ISLAND_TOP - GAP_TOP) * smoothstep(GAPS - 0.1, GAPS + 0.1, ring_noise);
        let off_ring = ((site.distance - site.radius).abs() - self.half_ring).max(0.0);
        let reef = ring_top - off_ring * REEF_SLOPE;
        if site.distance < site.radius { reef.max(-self.lagoon_depth) } else { reef }
    }
}

impl LandformKind for Atolls {
    fn stands_alone(&self) -> bool {
        true
    }

    /// Raises the sea floor to the reef, down its outer slope to where it meets
    /// the deepest floor, and never digs. The ring and lagoon are held for the
    /// atoll's biomes, the outer slope not.
    fn on_top(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, region: &Region) -> Overlay {
        let (edge, reach) = (self.half_ring + BIOME_REACH, self.half_ring + f64::from(ATOLL_REEF));
        let (mut reef, mut claim) = (f64::NEG_INFINITY, 0.0_f64);
        for site in standing_sites(seed, stream, at, self.spacing, self.radius, reach, region) {
            reef = reef.max(self.reef(seed, stream, &site));
            claim = claim.max(smoothstep(site.radius + edge, site.radius + self.half_ring, site.distance));
        }
        Overlay { ground: ground.max(reef), claim, fluid: None }
    }
}
