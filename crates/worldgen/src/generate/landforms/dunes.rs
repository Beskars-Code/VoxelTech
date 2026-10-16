//! Dunes: wind-shaped sand ridges across the region, each a long gentle slope
//! on the windward side and a short steep lee side, their crests bending and
//! their heights changing from ridge to ridge. One prevailing wind per world
//! and landform, so a dune field lines up the way real ones do.

use std::f64::consts::TAU;

use content::DuneShape;

use super::{LandformKind, Region};
use crate::generate::noise::{fractal_2d, smoothstep};
use crate::generate::random::roll;

/// Share of each ridge that is its steep lee side.
const LEE: f64 = 0.25;
/// How far crests bend off straight lines, in ridge spacings, and the size of those bends.
const BEND: f64 = 0.6;
const BEND_SIZE: f64 = 2.5;
/// The lowest ridge, as a share of the tallest.
const LOWEST: f64 = 0.4;
/// Streams past the region's own noise: the wind, the bends and the heights.
const WIND: u64 = 8;
const BENDS: u64 = 12;
const HEIGHTS: u64 = 16;

pub struct Dunes {
    height: f64,
    spacing: f64,
}

impl Dunes {
    pub fn new(shape: &DuneShape) -> Self {
        Self { height: f64::from(shape.height), spacing: f64::from(shape.spacing) }
    }

    /// From 0 in a trough to 1 on a crest.
    fn ridge(&self, seed: u64, stream: u64, (x, z): (f64, f64)) -> f64 {
        let wind = roll(seed, stream + WIND, 0, 0, 0) * TAU;
        let size = self.spacing * BEND_SIZE;
        let bend = BEND * fractal_2d(seed, stream + BENDS, x / size, z / size, 2);
        let phase = (x * wind.cos() + z * wind.sin()) / self.spacing + bend;
        let along = phase - phase.floor();
        // Up the windward slope, then down the lee side.
        let rise = if along < 1.0 - LEE { along / (1.0 - LEE) } else { (1.0 - along) / LEE };
        smoothstep(0.0, 1.0, rise)
    }
}

impl LandformKind for Dunes {
    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, strength: f64, _region: &Region) -> f64 {
        if ground <= 0.0 {
            return ground;
        }
        let size = self.spacing * 3.0;
        let tallness = LOWEST + (1.0 - LOWEST) * (0.5 + 0.5 * fractal_2d(seed, stream + HEIGHTS, at.0 / size, at.1 / size, 2));
        ground + self.height * tallness * self.ridge(seed, stream, at) * strength
    }
}
