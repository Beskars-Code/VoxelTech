//! Shapes other than trees: boulders (and vein outcrops), spires, fallen logs and bushes.

use content::{BlockRotation, BoulderShape, BushShape, Content, Facing, FallenLogShape, SpireShape};

use super::{Drawing, FeatureKind, Part, Put, size};
use crate::generate::noise::{fractal_3d, noise_3d};
use crate::generate::palette::Palette;
use crate::generate::QueryWork;
use crate::generate::random::{ACCENT, SHAPE, roll};

const LUMPS: u64 = 600;
const WOBBLE: u64 = 620;

pub struct BoulderKind {
    blocks: Vec<u16>,
    radius: [u32; 2],
}

/// A lumpy rock about a third sunk into the ground, of `blocks` with `accents` mixed in at `share`.
pub struct Boulder {
    base: i32,
    radius: f64,
    blocks: Vec<u16>,
    accents: Vec<u16>,
    share: f64,
}

pub struct SpireKind {
    bands: Vec<u16>,
    band_height: i32,
    height: [u32; 2],
    radius: [u32; 2],
}

struct Spire {
    base: i32,
    height: i32,
    radius: f64,
    bands: Vec<u16>,
    band_height: i32,
}

pub struct FallenLogKind {
    log: u16,
    rotation: BlockRotation,
    length: [u32; 2],
}

struct FallenLog {
    log: u16,
    rotation: BlockRotation,
    base: i32,
    length: i64,
    along_x: bool,
}

pub struct BushKind {
    leaves: u16,
    radius: [u32; 2],
}

struct Bush {
    leaves: u16,
    base: i32,
    radius: f64,
}

fn numbers(variants: &[String], palette: &Palette) -> Result<Vec<u16>, String> {
    variants.iter().map(|variant| palette.number(variant)).collect()
}

impl BoulderKind {
    pub fn new(shape: &BoulderShape, palette: &Palette) -> Result<Self, String> {
        Ok(Self { blocks: numbers(&shape.blocks, palette)?, radius: shape.radius })
    }
}

impl FeatureKind for BoulderKind {
    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32, work: &QueryWork<'_>) -> Option<Box<dyn Drawing>> {
        let radius = f64::from(size(roll_at(0), self.radius)) + roll_at(1) - 0.5;
        Some(work.boxed(Boulder::new(base, radius.max(1.0), work.copied(&self.blocks)?, Vec::new(), 0.0))?)
    }
}

impl Boulder {
    pub fn new(base: i32, radius: f64, blocks: Vec<u16>, accents: Vec<u16>, share: f64) -> Self {
        Self { base, radius, blocks, accents, share }
    }

    fn block(&self, seed: u64, x: i64, y: i32, z: i64) -> u16 {
        let pick = roll(seed, ACCENT, x, i64::from(y), z);
        let list = if pick < self.share && !self.accents.is_empty() { &self.accents } else { &self.blocks };
        let index = (roll(seed, SHAPE, x, i64::from(y), z) * list.len() as f64) as usize;
        list[index.min(list.len() - 1)]
    }
}

impl Drawing for Boulder {
    fn top(&self) -> i32 {
        self.base + (self.radius * 1.3).ceil() as i32
    }

    fn marker(&self) -> u16 {
        self.accents.first().copied().unwrap_or(self.blocks[0])
    }

    fn blocks(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let r = self.radius;
        let center_y = f64::from(self.base) - 1.0 + r * 0.35;
        let reach = r.ceil() as i64 + 1;
        for dy in -reach..=reach {
            work.step()?;
            for dz in -reach..=reach {
                work.step()?;
                for dx in -reach..=reach {
                    work.step()?;
                    let y = center_y.round() as i32 + dy as i32;
                    let (fx, fy, fz) = (dx as f64, f64::from(y) - center_y, dz as f64);
                    let lumps = fractal_3d(seed, LUMPS, (x + dx) as f64 / 3.0, f64::from(y) / 3.0, (z + dz) as f64 / 3.0, 2);
                    let distance = (fx * fx + fz * fz + (fy / 0.85).powi(2)).sqrt() / r;
                    if distance <= 1.0 + 0.3 * lumps {
                        put(x + dx, y, z + dz, self.block(seed, x + dx, y, z + dz), Part::Solid, Facing::Up)?;
                    }
                }
            }
        }
        Some(())
    }
}

impl SpireKind {
    pub fn new(shape: &SpireShape, palette: &Palette) -> Result<Self, String> {
        Ok(Self { bands: numbers(&shape.bands, palette)?, band_height: shape.band_height as i32, height: shape.height, radius: shape.radius })
    }
}

impl FeatureKind for SpireKind {
    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32, work: &QueryWork<'_>) -> Option<Box<dyn Drawing>> {
        Some(work.boxed(Spire {
            base,
            height: size(roll_at(0), self.height),
            radius: f64::from(size(roll_at(1), self.radius)),
            bands: work.copied(&self.bands)?,
            band_height: self.band_height,
        })?)
    }
}

impl Drawing for Spire {
    fn top(&self) -> i32 {
        self.base + self.height
    }

    fn marker(&self) -> u16 {
        self.bands[0]
    }

    /// A column that narrows toward its tip and wobbles a little, anchored three blocks into the ground.
    fn blocks(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let reach = self.radius.ceil() as i64;
        for y in self.base - 3..self.base + self.height {
            work.step()?;
            let t = (f64::from(y - self.base) / f64::from(self.height)).clamp(0.0, 1.0);
            let wobble = 0.35 * noise_3d(seed, WOBBLE, x as f64, f64::from(y) / 5.0, z as f64);
            let ring = (self.radius * (1.0 - t).powf(0.8) + 0.5 + wobble).min(self.radius);
            let band = self.bands[((y - self.base).div_euclid(self.band_height)).rem_euclid(self.bands.len() as i32) as usize];
            for dz in -reach..=reach {
                work.step()?;
                for dx in -reach..=reach {
                    work.step()?;
                    if ((dx * dx + dz * dz) as f64) <= ring * ring {
                        put(x + dx, y, z + dz, band, Part::Solid, Facing::Up)?;
                    }
                }
            }
        }
        Some(())
    }
}

impl FallenLogKind {
    pub fn new(shape: &FallenLogShape, palette: &Palette, content: &Content) -> Result<Self, String> {
        let rotation = content.block_of(&shape.log).expect("feature block references are checked").rotation;
        Ok(Self { log: palette.number(&shape.log)?, rotation, length: shape.length })
    }
}

impl FeatureKind for FallenLogKind {
    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32, work: &QueryWork<'_>) -> Option<Box<dyn Drawing>> {
        Some(work.boxed(FallenLog { log: self.log, rotation: self.rotation, base, length: i64::from(size(roll_at(0), self.length)), along_x: roll_at(1) < 0.5 })?)
    }
}

impl Drawing for FallenLog {
    fn top(&self) -> i32 {
        self.base
    }

    fn marker(&self) -> u16 {
        self.log
    }

    fn blocks(&self, _seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let facing = self.rotation.facing_against(if self.along_x { Facing::East } else { Facing::South });
        for step in 0..self.length {

            work.step()?;
            let (bx, bz) = if self.along_x { (x + step, z) } else { (x, z + step) };
            put(bx, self.base, bz, self.log, Part::Solid, facing)?;
        }
        Some(())
    }
}

impl BushKind {
    pub fn new(shape: &BushShape, palette: &Palette) -> Result<Self, String> {
        Ok(Self { leaves: palette.number(&shape.leaves)?, radius: shape.radius })
    }
}

impl FeatureKind for BushKind {
    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32, work: &QueryWork<'_>) -> Option<Box<dyn Drawing>> {
        Some(work.boxed(Bush { leaves: self.leaves, base, radius: f64::from(size(roll_at(0), self.radius)) })?)
    }
}

impl Drawing for Bush {
    fn top(&self) -> i32 {
        self.base + self.radius.ceil() as i32
    }

    fn marker(&self) -> u16 {
        self.leaves
    }

    /// A low dome of leaves with a ragged edge.
    fn blocks(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let reach = self.radius.ceil() as i64;
        for dy in 0..=reach {
            work.step()?;
            for dz in -reach..=reach {
                work.step()?;
                for dx in -reach..=reach {
                    work.step()?;
                    let y = self.base + dy as i32;
                    let edge = self.radius * self.radius * (0.7 + 0.4 * roll(seed, SHAPE, x + dx, i64::from(y), z + dz));
                    if ((dx * dx + dz * dz) as f64) + (dy as f64 * 1.4).powi(2) <= edge {
                        put(x + dx, y, z + dz, self.leaves, Part::Soft, Facing::Up)?;
                    }
                }
            }
        }
        Some(())
    }
}
