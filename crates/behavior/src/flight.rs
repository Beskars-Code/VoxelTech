//! Flying: whether a straight flight is open, how high the ground is under a
//! spot, and spots in the air to fly through.

use crate::dice::Dice;
use crate::path::cell;
use crate::senses::{Block, Senses};

/// How far apart a flight's checks are along its line, in blocks.
const CHECK_EVERY: f64 = 0.35;
/// How far down it looks for the ground under a spot, in blocks.
const DEEPEST: i32 = 40;

/// A flying body's size in blocks.
#[derive(Clone, Copy)]
pub(crate) struct Flyer {
    pub half_width: f64,
    pub height: f64,
}

impl Flyer {
    pub(crate) fn of(body: &content::Body) -> Self {
        Self { half_width: f64::from(body.width) / 2.0, height: f64::from(body.height) }
    }
}

/// Whether the body, feet at `at`, overlaps nothing solid (water is fine to fly over, not into).
pub(crate) fn fits(senses: &impl Senses, flyer: Flyer, at: [f64; 3]) -> bool {
    let [x, y, z] = at;
    let w = flyer.half_width * 0.9;
    let corners = [x - w, x + w].into_iter().flat_map(|x| [y + 0.01, y + flyer.height * 0.99].into_iter().flat_map(move |y| [z - w, z + w].map(|z| [x, y, z])));
    corners.map(cell).all(|block| senses.block(block) == Block::Open)
}

/// Whether the body can fly straight from `from` to `to`.
pub(crate) fn open_line(senses: &impl Senses, flyer: Flyer, from: [f64; 3], to: [f64; 3]) -> bool {
    let offset = [to[0] - from[0], to[1] - from[1], to[2] - from[2]];
    let length = (offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]).sqrt();
    let checks = (length / CHECK_EVERY).ceil().max(1.0) as usize;
    (1..=checks).all(|index| {
        let share = index as f64 / checks as f64;
        fits(senses, flyer, [from[0] + offset[0] * share, from[1] + offset[1] * share, from[2] + offset[2] * share])
    })
}

/// The height of the top of the first solid (or water) block under `at`; None when there is none within reach.
pub(crate) fn ground_under(senses: &impl Senses, at: [f64; 3]) -> Option<f64> {
    let [x, y, z] = cell(at);
    (0..DEEPEST).map(|down| [x, y - down, z]).find(|&block| senses.block(block) != Block::Open).map(|block| f64::from(block[1] + 1))
}

/// A spot to fly through within `radius` across of `around`, `height` above the ground under it, that the body
/// can reach straight from `from`; None when a few tries find none.
pub(crate) fn spot(senses: &impl Senses, flyer: Flyer, dice: &mut Dice, from: [f64; 3], around: [f64; 3], radius: f64, height: [f64; 2]) -> Option<[f64; 3]> {
    for _ in 0..6 {
        let [x, z] = [around[0] + dice.between(-radius, radius), around[2] + dice.between(-radius, radius)];
        let look_from = [x, from[1].max(around[1]) + height[1] + 4.0, z];
        let Some(ground) = ground_under(senses, look_from) else { continue };
        let at = [x, ground + dice.between(height[0], height[1]), z];
        if fits(senses, flyer, at) && open_line(senses, flyer, from, at) {
            return Some(at);
        }
    }
    None
}
