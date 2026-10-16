//! Canyons: the ground rises inside the region, then a network of winding,
//! steep-walled channels cuts into it. The channels follow the line where a
//! smooth layered noise crosses zero; the noise's value over its slope says
//! roughly how far a column is from that line, in blocks, so canyons keep about
//! the same width. The river map sees only the raised ground, not the cuts:
//! a 256-block drainage cell on a canyon floor would otherwise fill as a lake.

use content::CanyonShape;

use super::{LandformKind, Region};
use crate::generate::noise::{fractal_2d, smoothstep};

/// How far the channels wander off the noise's own curves, in blocks, and the size of those bends.
const WANDER: f64 = 60.0;
const WANDER_SIZE: f64 = 200.0;
/// Layers of the channel noise; its layers turn, so channels never line up with the grid.
const OCTAVES: u32 = 2;
/// How far apart the channel noise is sampled for its slope, as a share of the spacing.
const SLOPE_STEP: f64 = 0.02;
/// Noise streams past the region's own, for the channels and their wander.
const CHANNEL: u64 = 8;
const WANDER_X: u64 = 12;
const WANDER_Z: u64 = 16;
/// Share of the half width that is flat floor; the rest is wall.
const FLOOR: f64 = 0.55;
/// The lowest a canyon floor goes, in blocks above sea level, so canyons stay dry.
const LOWEST_FLOOR: f64 = 2.0;

pub struct Canyons {
    lift: f64,
    depth: f64,
    half_width: f64,
    spacing: f64,
}

impl Canyons {
    pub fn new(shape: &CanyonShape) -> Self {
        Self { lift: f64::from(shape.lift), depth: f64::from(shape.depth), half_width: f64::from(shape.width) / 2.0, spacing: f64::from(shape.spacing) }
    }
}

/// From 1 on the floor of a winding channel to 0 past its rim: channels
/// `half_width` each side of the line where a layered noise crosses zero,
/// about `spacing` apart. Canyons and fjords cut along these.
pub(super) fn channel_cut(seed: u64, stream: u64, (x, z): (f64, f64), spacing: f64, half_width: f64) -> f64 {
    let wander = |offset: u64| WANDER * fractal_2d(seed, stream + offset, x / WANDER_SIZE, z / WANDER_SIZE, 2);
    let (wx, wz) = (x + wander(WANDER_X), z + wander(WANDER_Z));
    let channel = |x: f64, z: f64| fractal_2d(seed, stream + CHANNEL, x / spacing, z / spacing, OCTAVES);
    let value = channel(wx, wz);
    let step = spacing * SLOPE_STEP;
    let slope = (channel(wx + step, wz) - value).hypot(channel(wx, wz + step) - value) / step;
    let distance = value.abs() / slope.max(1e-9);
    1.0 - smoothstep(half_width * FLOOR, half_width, distance)
}

impl LandformKind for Canyons {
    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, strength: f64, region: &Region) -> f64 {
        if ground <= 0.0 {
            return ground;
        }
        let lifted = ground + self.lift * strength;
        if region.coarse() {
            return lifted;
        }
        let carved = lifted - self.depth * channel_cut(seed, stream, at, self.spacing, self.half_width) * strength;
        carved.max(LOWEST_FLOOR.min(lifted))
    }
}
