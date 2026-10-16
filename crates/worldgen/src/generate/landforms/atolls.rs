//! Atolls: rings of low islands in shallow seas, broken by a few gaps, around
//! a lagoon of shallow water. The reef slopes steeply from the ring down to
//! the sea floor outside. Like volcanoes, an atoll stands whole wherever its
//! center is in the region, at most one per square of the grid, on top of any
//! other landform. Stand on a sea region (`place: sea`).

use std::f64::consts::TAU;

use content::{ATOLL_REEF, AtollShape};

use super::{LandformKind, Region, span};
use crate::generate::noise::{fractal_2d, smoothstep};
use crate::generate::random::roll;

/// The ring's islands, in blocks above sea level (low enough to be shore).
const ISLAND_TOP: f64 = 2.0;
/// Where the ring dips below the sea, in blocks above sea level (negative).
const GAP_TOP: f64 = -1.5;
/// Gaps open where the ring's noise falls under this.
const GAPS: f64 = -0.15;
/// How many blocks the reef drops per block away from the ring.
const REEF_SLOPE: f64 = 1.5;
/// The presence of the outer reef slope: too little to pick the atoll's biomes, enough to be shaped.
const REEF_PRESENCE: f64 = 0.01;
/// An atoll needs its region this strongly at its center to stand.
const STANDS: f64 = 0.5;
/// Streams past the region's own noise: the atolls' rolls and their gaps.
const ATOLLS: u64 = 8;
const RING: u64 = 12;

pub struct Atolls {
    spacing: f64,
    radius: [u32; 2],
    half_ring: f64,
    lagoon_depth: f64,
}

/// One standing atoll near a column.
struct Atoll {
    radius: f64,
    distance: f64,
    /// Which way the column lies from the center, from 0 to 1 around the ring.
    turn: f64,
    /// Where its ring's gaps fall, from a roll of its own.
    gaps: f64,
}

impl Atolls {
    pub fn new(shape: &AtollShape) -> Self {
        Self { spacing: f64::from(shape.spacing), radius: shape.radius, half_ring: f64::from(shape.ring_width) / 2.0, lagoon_depth: f64::from(shape.lagoon_depth) }
    }

    /// The atolls standing in the squares around `(x, z)` whose reef reaches it.
    fn atolls<'a>(&'a self, seed: u64, stream: u64, (x, z): (f64, f64), region: &'a Region) -> impl Iterator<Item = Atoll> + 'a {
        let (cell_x, cell_z) = ((x / self.spacing).floor() as i64, (z / self.spacing).floor() as i64);
        (-1..=1).flat_map(move |dz| (-1..=1).map(move |dx| (cell_x + dx, cell_z + dz))).filter_map(move |(cx, cz)| {
            let pick = |n: i64| roll(seed, stream + ATOLLS, cx, cz, n);
            let center = ((cx as f64 + pick(0)) * self.spacing, (cz as f64 + pick(1)) * self.spacing);
            let radius = span(pick(2), self.radius);
            let distance = (x - center.0).hypot(z - center.1);
            // The cheap distance test first; the region at the center costs noise.
            let reaches = distance < radius + self.half_ring + f64::from(ATOLL_REEF);
            let turn = ((z - center.1).atan2(x - center.0) / TAU).rem_euclid(1.0);
            (reaches && region.at(center.0, center.1) >= STANDS).then(|| Atoll { radius, distance, turn, gaps: pick(3) * 100.0 })
        })
    }

    /// The reef's height at a column of one atoll: islands on the ring (with
    /// gaps), sloping down outside, and the lagoon's floor inside.
    fn reef(&self, seed: u64, stream: u64, atoll: &Atoll) -> f64 {
        // Noise around the ring, read on a circle so it meets itself.
        let (around_x, around_z) = ((atoll.turn * TAU).cos() * 2.0, (atoll.turn * TAU).sin() * 2.0);
        let ring_noise = fractal_2d(seed, stream + RING, around_x + atoll.gaps, around_z, 2);
        let ring_top = GAP_TOP + (ISLAND_TOP - GAP_TOP) * smoothstep(GAPS - 0.1, GAPS + 0.1, ring_noise);
        let off_ring = ((atoll.distance - atoll.radius).abs() - self.half_ring).max(0.0);
        let reef = ring_top - off_ring * REEF_SLOPE;
        if atoll.distance < atoll.radius { reef.max(-self.lagoon_depth) } else { reef }
    }
}

impl LandformKind for Atolls {
    /// An atoll holds its ring and lagoon, wherever its center stands, for its
    /// biomes; the reef's outer slope only barely, so it is still drawn there.
    fn presence(&self, seed: u64, stream: u64, at: (f64, f64), region: &Region) -> f64 {
        let held = |atoll: Atoll| smoothstep(atoll.radius + self.half_ring + 8.0, atoll.radius + self.half_ring, atoll.distance).max(REEF_PRESENCE);
        self.atolls(seed, stream, at, region).map(held).fold(0.0, f64::max)
    }

    fn stands_alone(&self) -> bool {
        true
    }

    /// Raises the sea floor to the reef (never digs), eased by `strength` at the reef's edge.
    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, _strength: f64, region: &Region) -> f64 {
        let reef = self.atolls(seed, stream, at, region).map(|atoll| self.reef(seed, stream, &atoll)).fold(f64::NEG_INFINITY, f64::max);
        ground.max(reef)
    }
}
