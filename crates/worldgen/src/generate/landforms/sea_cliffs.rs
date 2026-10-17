//! Sea cliffs: the land along the coast rises to a cliff top within a block or
//! so of the shoreline, so the coast is a sheer wall over the sea, and sea
//! stacks (towers like a spire field's) stand in the shallow water in front,
//! nearly as tall as the cliff. Stand on a coast region (`place: coast`).

use content::SeaCliffShape;

use super::spires::{TowerField, tallest_tower};
use super::{LandformKind, Region};
use crate::generate::noise::{fractal_2d, smoothstep};

/// The land reaches the cliff top this many blocks above sea level: the shore is nearly flat
/// for tens of blocks, so a small height makes a sheer drop with a narrow beach at its foot.
const RISE: f64 = 0.1;
/// How much the cliff top rises and falls along the coast, as a share of its height, and over how far.
const TOP_WOBBLE: f64 = 0.25;
const TOP_WOBBLE_SIZE: f64 = 300.0;
/// The lowest stack, as a share of the cliff top.
const LOWEST_STACK: f64 = 0.55;
/// Stacks stand only in water at most this deep, in blocks, shrinking from half as deep.
const STACK_WATER: f64 = 14.0;
/// Streams past the region's own noise: the cliff top's wobble and the stacks.
const TOP: u64 = 8;
const STACKS: u64 = 20;

pub struct SeaCliffs {
    height: f64,
    stacks: TowerField,
}

impl SeaCliffs {
    pub fn new(shape: &SeaCliffShape) -> Self {
        Self {
            height: f64::from(shape.height),
            stacks: TowerField { spacing: f64::from(shape.stack_spacing), chance: f64::from(shape.stack_chance), radius: shape.stack_radius },
        }
    }
}

impl LandformKind for SeaCliffs {
    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, strength: f64, _region: &Region) -> f64 {
        let wobble = 1.0 + TOP_WOBBLE * fractal_2d(seed, stream + TOP, at.0 / TOP_WOBBLE_SIZE, at.1 / TOP_WOBBLE_SIZE, 2);
        let top = self.height * wobble;
        if ground > 0.0 {
            return ground + top * strength * smoothstep(0.0, RISE, ground);
        }
        let shallow = smoothstep(-STACK_WATER, -STACK_WATER / 2.0, ground);
        if shallow <= 0.0 {
            return ground;
        }
        // A stack climbs from the sea floor to its own top, sinking with the region and in deeper water.
        let stack = tallest_tower(seed, stream + STACKS, at, &self.stacks, |roll, _| (top * (LOWEST_STACK + (1.0 - LOWEST_STACK) * roll) - ground, 1.0)).rise;
        ground + stack * strength * shallow
    }
}
