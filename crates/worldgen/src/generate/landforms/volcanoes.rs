//! Volcanoes: lone cones with a crater, at most one in each square of the
//! grid. Whether a cone stands is decided at its center, so a cone is never cut
//! in half by its region's edge; its biome covers the cone itself. A cone
//! stands alone, on top of whatever other landform is there (a mesa).

use content::VolcanoShape;

use super::{LandformKind, Region, span};
use crate::generate::noise::smoothstep;
use crate::generate::random::roll;

/// How concave the flanks are: higher is steeper near the top.
const FLANK: f64 = 1.6;
/// The crater floor's height, as a share of the rim's.
const CRATER_FLOOR: f64 = 0.55;
/// A volcano needs its region this strongly at its center to stand.
const STANDS: f64 = 0.5;
/// A stream past the region's own noise, for the cones' rolls.
const CONES: u64 = 8;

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
    /// A volcano holds its own cone, wherever its center stands.
    fn presence(&self, seed: u64, stream: u64, at: (f64, f64), region: &Region) -> f64 {
        self.cones(seed, stream, at, region).map(|cone| smoothstep(cone.radius, cone.radius * 0.8, cone.distance)).fold(0.0, f64::max)
    }

    fn stands_alone(&self) -> bool {
        true
    }

    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, strength: f64, region: &Region) -> f64 {
        let rise = self.cones(seed, stream, at, region).map(|cone| self.cone(cone.height, cone.radius, cone.distance)).fold(0.0, f64::max);
        ground + rise * strength
    }
}

/// One standing volcano near a column.
struct Cone {
    height: f64,
    radius: f64,
    distance: f64,
}

impl Volcanoes {
    /// The volcanoes standing in the squares around `(x, z)` whose foot reaches it.
    fn cones<'a>(&'a self, seed: u64, stream: u64, (x, z): (f64, f64), region: &'a Region) -> impl Iterator<Item = Cone> + 'a {
        let (cell_x, cell_z) = ((x / self.spacing).floor() as i64, (z / self.spacing).floor() as i64);
        (-1..=1).flat_map(move |dz| (-1..=1).map(move |dx| (cell_x + dx, cell_z + dz))).filter_map(move |(cx, cz)| {
            let pick = |n: i64| roll(seed, stream + CONES, cx, cz, n);
            let center = ((cx as f64 + pick(0)) * self.spacing, (cz as f64 + pick(1)) * self.spacing);
            let radius = span(pick(2), self.radius);
            let distance = (x - center.0).hypot(z - center.1);
            // The cheap distance test first; the region at the center costs noise.
            (distance < radius && region.at(center.0, center.1) >= STANDS).then(|| Cone { height: span(pick(3), self.height), radius, distance })
        })
    }
}
