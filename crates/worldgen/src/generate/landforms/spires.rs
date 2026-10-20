//! Spire fields: rock towers standing close together, with steep walls and
//! nearly flat tops, at most one in each square of the grid. A tower stays
//! inside the squares around its own, so a column only looks at its
//! neighbors. Like a volcano, a tower's height is decided at its center, by
//! how strongly the region holds it there, and it stands on top of whatever
//! landform won its columns, so every tower stands whole; its top is as flat as
//! the ground that landform leaves under it (a mesa's terrace step shows on a
//! tower across it). A tower claims its own columns for the landform's biome
//! as far as it rises above the hills. The same tower shape makes sea stacks
//! and, upside down, sinkholes.

use content::SpireFieldShape;

use super::{LandformKind, Overlay, Region, span};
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
/// A tower standing at least this strongly at its center claims its columns fully for the
/// landform's biome (a spire tower also needs to rise above the hills, see `Spires::on_top`).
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
/// strongly a tower holds it (1 on the top of one standing strongly enough by
/// `CLAIMS`, falling down its wall).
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
}

impl LandformKind for Spires {
    /// The towers, on land. The river map (coarse) sees none: they are too narrow
    /// for its cells. A claim takes the hills off the column, so a tower claims
    /// only as much as it rises above the highest hills: it never sinks below the
    /// ground around it, and one too low to show leaves no patch of its biome.
    fn on_top(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, region: &Region) -> Overlay {
        if !self.field.stands_on(ground, region) {
            return Overlay { ground, claim: 0.0, fluid: None };
        }
        let towers = self.field.held_by(seed, stream, at, self.height, region);
        let claim = if region.hill_height > 0.0 { towers.claim.min(towers.rise / region.hill_height) } else { towers.claim };
        Overlay { ground: ground + towers.rise, claim, fluid: None }
    }
}

impl TowerField {
    /// Whether towers may stand on a column: land, in the full map, near the
    /// landform's climate (a cheap test that spares the towers' noise elsewhere).
    pub(super) fn stands_on(&self, ground: f64, region: &Region) -> bool {
        ground > 0.0 && !region.coarse() && region.climate_near()
    }

    /// The towers over `at`, each `size` (by its roll) times the region's hold at its center.
    pub(super) fn held_by(&self, seed: u64, stream: u64, at: (f64, f64), size: [u32; 2], region: &Region) -> TowersHere {
        tallest_tower(seed, stream, at, self, |roll, center| {
            let share = region.at(center.0, center.1);
            (span(roll, size) * share, share)
        })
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
        // The cheap tests first, then the tower's share (zero outside its field almost
        // everywhere), and the wall's bumps last: both cost noise.
        if pick(0) >= field.chance || distance >= widest {
            continue;
        }
        let (height, share) = height_of(pick(4), center);
        if share <= 0.0 {
            continue;
        }
        let wobble = 1.0 + WOBBLE * fractal_2d(seed, stream + WALL_BUMPS, x / WOBBLE_SIZE, z / WOBBLE_SIZE, 2);
        let edge = span(pick(3), field.radius) * wobble;
        if distance >= edge {
            continue;
        }
        let wall = smoothstep(edge, edge * (1.0 - WALL), distance);
        here.rise = here.rise.max(height * (1.0 - DOME * (distance / edge).powi(2)) * wall);
        here.claim = here.claim.max(smoothstep(CLAIMS[0], CLAIMS[1], share) * wall);
    }
    here
}
