//! Spire fields: rock towers standing close together, with steep walls and
//! nearly flat tops, at most one in each square of the grid. A tower stays
//! inside the squares around its own, so a column only looks at its
//! neighbors. Like a volcano, a tower's height is decided at its center, by
//! how strongly the region holds it there, so every tower stands whole with a
//! flat top, and it claims its own columns for the landform's biome. The same
//! tower shape makes sea stacks and, upside down, sinkholes.

use content::SpireFieldShape;

use super::{LandformKind, Region, span};
use crate::generate::noise::{fractal_2d, smoothstep};
use crate::generate::random::roll;

/// How far a tower's wall wanders in and out, as a share of its radius.
const WOBBLE: f64 = 0.18;
/// Size of the wall's bumps, in blocks.
const WOBBLE_SIZE: f64 = 7.0;
/// Share of the radius over which the wall climbs from the ground to the top.
const WALL: f64 = 0.2;
/// How much lower a top's edge sits than its middle, as a share of its height.
const DOME: f64 = 0.1;
/// A tower standing at least this strongly at its center claims its columns fully for the landform's biome.
const CLAIMS: [f64; 2] = [0.05, 0.3];
/// Streams past the region's own noise: the towers' rolls and their walls' bumps.
const TOWERS: u64 = 8;
const WALL_BUMPS: u64 = 12;

/// Towers on a grid: at most one in each square `spacing` wide, standing by `chance`, `radius` wide.
pub(super) struct TowerField {
    pub spacing: f64,
    pub chance: f64,
    pub radius: [u32; 2],
}

/// The towers over one column: how much the tallest raises it, and how
/// strongly a tower holds it (1 on the top of one standing more than a sliver,
/// falling down its wall).
#[derive(Default)]
pub(super) struct TowersHere {
    pub rise: f64,
    pub claim: f64,
}

pub struct Spires {
    field: TowerField,
    height: [u32; 2],
}

impl Spires {
    pub fn new(shape: &SpireFieldShape) -> Self {
        Self { field: TowerField { spacing: f64::from(shape.spacing), chance: f64::from(shape.chance), radius: shape.radius }, height: shape.height }
    }

    /// Each tower as tall as its roll, times the region's hold at its center.
    fn towers(&self, seed: u64, stream: u64, at: (f64, f64), region: &Region) -> TowersHere {
        tallest_tower(seed, stream, at, &self.field, |roll, center| {
            let share = region.at(center.0, center.1);
            (span(roll, self.height) * share, share)
        })
    }
}

impl LandformKind for Spires {
    /// The region's hold, or a tower's own columns, whichever is stronger. The
    /// river map (coarse) sees no towers: they are too narrow for its cells.
    fn presence(&self, seed: u64, stream: u64, at: (f64, f64), region: &Region) -> f64 {
        if !region.climate_fits() || region.coarse() {
            return 0.0;
        }
        region.here().max(self.towers(seed, stream, at, region).claim)
    }

    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, _strength: f64, region: &Region) -> f64 {
        if ground <= 0.0 || region.coarse() {
            return ground;
        }
        ground + self.towers(seed, stream, at, region).rise
    }
}

/// The towers of a field over `(x, z)`. `height_of` gets each tower's roll (0
/// to 1) and center, and gives its full height and its share (0 to 1) of
/// the field there; the result keeps the most raised and the strongest claim.
pub(super) fn tallest_tower(
    seed: u64,
    stream: u64,
    (x, z): (f64, f64),
    field: &TowerField,
    height_of: impl Fn(f64, (f64, f64)) -> (f64, f64),
) -> TowersHere {
    let (cell_x, cell_z) = ((x / field.spacing).floor() as i64, (z / field.spacing).floor() as i64);
    let widest = f64::from(field.radius[1]) * (1.0 + WOBBLE);
    let mut here = TowersHere::default();
    for (cx, cz) in (-1..=1).flat_map(|dz| (-1..=1).map(move |dx| (cell_x + dx, cell_z + dz))) {
        let pick = |n: i64| roll(seed, stream + TOWERS, cx, cz, n);
        let center = ((cx as f64 + pick(1)) * field.spacing, (cz as f64 + pick(2)) * field.spacing);
        let distance = (x - center.0).hypot(z - center.1);
        // The cheap tests first: the wall's bumps and the tower's share cost noise.
        if pick(0) >= field.chance || distance >= widest {
            continue;
        }
        let wobble = 1.0 + WOBBLE * fractal_2d(seed, stream + WALL_BUMPS, x / WOBBLE_SIZE, z / WOBBLE_SIZE, 2);
        let edge = span(pick(3), field.radius) * wobble;
        if distance >= edge {
            continue;
        }
        let (height, share) = height_of(pick(4), center);
        let wall = smoothstep(edge, edge * (1.0 - WALL), distance);
        here.rise = here.rise.max(height * (1.0 - DOME * (distance / edge).powi(2)) * wall);
        here.claim = here.claim.max(smoothstep(CLAIMS[0], CLAIMS[1], share) * wall);
    }
    here
}
