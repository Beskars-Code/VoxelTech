//! Ground cover: plants on top of the ground (grass, flowers, bamboo). Each column
//! decides its own plant from its seed and its biome, so cover never reaches
//! into another chunk (Rule 4). A stack (bamboo) grows straight up; a plant
//! taking several cells (tall grass) is a stack of its own parts.

use content::{Content, CoverPlace, GroundCover};

use super::noise::fractal_2d;
use super::palette::Palette;
use super::random::{COVER, between, roll};

/// Size of a ground-cover patch, in blocks.
const PATCH: f64 = 9.0;

/// One plant a biome grows, with its blocks as palette numbers.
pub struct CoverKind {
    /// Bottom up; the second to last repeats for stacks taller than the list.
    plant: Vec<u16>,
    chance: f64,
    height: [u32; 2],
    clumps: f64,
    on: CoverPlace,
    /// Only above this vein (its ID).
    vein: Option<String>,
    /// Whether the stack is one block taking all its cells (tall grass), each cell holding its next part.
    whole: bool,
}

/// A plant stack, bottom up.
pub struct Stack {
    pub blocks: Vec<u16>,
    /// Whether it is one block taking all its cells (tall grass): the cell `n` up holds its part `n`.
    pub whole: bool,
}

impl CoverKind {
    pub fn new(cover: &GroundCover, content: &Content, palette: &Palette) -> Result<Self, String> {
        Ok(Self {
            whole: cover.plant.iter().any(|plant| content.block_of(plant).is_some_and(|block| !block.footprint.is_single())),
            plant: cover.plant.iter().map(|plant| palette.number(plant)).collect::<Result<_, _>>()?,
            chance: f64::from(cover.chance),
            height: cover.height,
            clumps: f64::from(cover.clumps),
            on: cover.on,
            vein: cover.vein.as_ref().map(|vein| vein.as_str().to_string()),
        })
    }

    /// Whether this plant grows at `(x, z)`: its chance, raised inside patches and
    /// lowered between them, and its vein when it needs one.
    fn grows(&self, seed: u64, (x, z): (i64, i64), index: i64, vein_under: &impl Fn(&str) -> bool) -> bool {
        let pick = roll(seed, COVER, x, z, index);
        // Patches at most double-and-a-half the chance; skip the noise when the roll cannot pass.
        if pick >= self.chance * (1.0 + 1.5 * self.clumps) {
            return false;
        }
        let patch = 0.5 + 0.5 * fractal_2d(seed, COVER + 1 + index as u64, x as f64 / PATCH, z as f64 / PATCH, 2);
        let inside = ((patch - 0.4) / 0.3).clamp(0.0, 1.0);
        let density = 1.0 + self.clumps * (2.5 * inside * inside * (3.0 - 2.0 * inside) - 1.0);
        pick < self.chance * density && self.vein.as_deref().is_none_or(vein_under)
    }

    /// The blocks of a stack `height` tall, bottom up.
    fn stack(&self, height: usize) -> Vec<u16> {
        let last = self.plant.len() - 1;
        (0..height).map(|level| if level + 1 == height { self.plant[last] } else { self.plant[level.min(last.saturating_sub(1))] }).collect()
    }
}

/// The plant stack growing at `(x, z)`, bottom up: the first of the biome's
/// plants for this kind of spot whose roll passes. `vein_under` tells whether
/// a vein (by ID) lies under the column.
pub fn grow(seed: u64, (x, z): (i64, i64), kinds: &[CoverKind], on: CoverPlace, vein_under: impl Fn(&str) -> bool) -> Option<Stack> {
    let (index, kind) =
        kinds.iter().enumerate().filter(|(_, kind)| kind.on == on).find(|&(index, kind)| kind.grows(seed, (x, z), index as i64, &vein_under))?;
    let height = between(roll(seed, COVER, x, z, 100 + index as i64), kind.height) as usize;
    Some(Stack { blocks: kind.stack(height), whole: kind.whole })
}
