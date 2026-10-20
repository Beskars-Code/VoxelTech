//! Pools: water in a round bowl sunk into the ground, ringed by rim blocks
//! (a hot spring's colored bands, an oasis's sand), with an optional block in
//! the middle of the bottom (a steam vent). The water's surface sits where the
//! ground's top was, and the rims go a few blocks down, so on gentle slopes the
//! rim holds the water like a terrace. Every block is carved (`Part::Carve`), so
//! trees and rocks nearby draw over the pool instead of being cut by it.

use content::{Facing, PoolShape};

use super::{Drawing, FeatureKind, Part, Put, size};
use crate::generate::AIR;
use crate::generate::palette::Palette;
use crate::generate::QueryWork;
use crate::generate::random::{SHAPE, roll};

/// How far rim blocks reach below the water's surface, to close slopes.
const RIM_DEPTH: i32 = 3;
/// Blocks cleared above the water, so grass and slopes never hang over it.
const CLEAR_ABOVE: i32 = 4;
/// How far the edge of the water and rings wanders, in blocks.
const RAGGED: f64 = 0.6;

pub struct PoolKind {
    water: u16,
    rim: Vec<u16>,
    center: Option<u16>,
    radius: [u32; 2],
    depth: [u32; 2],
}

struct Pool {
    water: u16,
    rim: Vec<u16>,
    center: Option<u16>,
    /// The water's surface: where the ground's top was.
    level: i32,
    radius: f64,
    depth: f64,
}

impl PoolKind {
    pub fn new(shape: &PoolShape, palette: &Palette) -> Result<Self, String> {
        Ok(Self {
            water: palette.number(&shape.water)?,
            rim: shape.rim.iter().map(|block| palette.number(block)).collect::<Result<_, _>>()?,
            center: shape.center.as_deref().map(|block| palette.number(block)).transpose()?,
            radius: shape.radius,
            depth: shape.depth,
        })
    }
}

impl FeatureKind for PoolKind {
    /// Ground that falls by more than the rims reach down across the pool would leave it hanging.
    fn steepest(&self) -> f64 {
        f64::from(RIM_DEPTH) / (f64::from(self.radius[1]) + self.rim.len() as f64 + 1.0)
    }

    /// Two pools at different levels would cut each other's water.
    fn keeps_to_its_cell(&self) -> bool {
        true
    }

    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32, work: &QueryWork<'_>) -> Option<Box<dyn Drawing>> {
        Some(work.boxed(Pool {
            water: self.water,
            rim: work.copied(&self.rim)?,
            center: self.center,
            level: base - 1,
            radius: f64::from(size(roll_at(0), self.radius)) + roll_at(1) - 0.5,
            depth: f64::from(size(roll_at(2), self.depth)),
        })?)
    }
}

impl Drawing for Pool {
    fn top(&self) -> i32 {
        self.level + CLEAR_ABOVE
    }

    fn marker(&self) -> u16 {
        self.water
    }

    fn blocks(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let outer = self.radius + self.rim.len() as f64;
        let reach = outer.ceil() as i64 + 1;
        for dz in -reach..=reach {
            work.step()?;
            for dx in -reach..=reach {
                work.step()?;
                let edge = RAGGED * (roll(seed, SHAPE, x + dx, i64::from(self.level), z + dz) - 0.5);
                let out = ((dx * dx + dz * dz) as f64).sqrt() + edge;
                if out <= self.radius {
                    self.water_column(x + dx, z + dz, out, dx == 0 && dz == 0, work, put)?;
                } else if out <= outer {
                    self.rim_column(x + dx, z + dz, out, work, put)?;
                }
            }
        }
        Some(())
    }
}

impl Pool {
    /// Water down to a bowl-shaped bottom lined with the first rim, and the center block in the middle.
    fn water_column(&self, x: i64, z: i64, out: f64, middle: bool, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let deep = ((self.depth * (1.0 - (out / self.radius).powi(2))).round() as i32).max(1);
        let bottom = self.level - deep;
        for y in bottom + 1..=self.level {
            work.step()?;
            put(x, y, z, self.water, Part::Carve, Facing::Up)?;
        }
        let lining = if middle { self.center.unwrap_or(self.rim[0]) } else { self.rim[0] };
        put(x, bottom, z, lining, Part::Carve, Facing::Up)?;
        self.clear_above(x, z, work, put)?;
        Some(())
    }

    /// One rim ring's column, reaching down to close a gentle slope.
    fn rim_column(&self, x: i64, z: i64, out: f64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let ring = self.rim[((out - self.radius) as usize).min(self.rim.len() - 1)];
        for y in self.level - RIM_DEPTH..=self.level {
            work.step()?;
            put(x, y, z, ring, Part::Carve, Facing::Up)?;
        }
        self.clear_above(x, z, work, put)?;
        Some(())
    }

    fn clear_above(&self, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        for y in self.level + 1..=self.level + CLEAR_ABOVE {

            work.step()?;
            put(x, y, z, AIR, Part::Carve, Facing::Up)?;
        }
        Some(())
    }
}
