//! Flying to the top of a block (a branch, a log) and landing there.

use content::Perch;
use movement::Gait;

use super::Start;
use super::fly_around::take_off;
use crate::dice::Dice;
use crate::flight;
use crate::path::cell;
use crate::plan::Plan;
use crate::senses::{Block, Senses};
use crate::think::Creature;

/// It comes down onto its perch from this high above it, in blocks.
const APPROACH: f64 = 1.0;
/// It looks for a perch this far above and below where it is, in blocks.
const ABOVE: i32 = 8;
const BELOW: i32 = 24;

pub(super) fn start(goal: &Perch, senses: &impl Senses, creature: &Creature, dice: &mut Dice) -> Option<Start> {
    let speed = creature.fly_speed()?;
    let flyer = creature.flyer();
    let mut points = vec![creature.at.position];
    if !creature.at.flying {
        points.push(take_off(senses, creature)?);
    }
    let from = *points.last().expect("starts with one");
    let radius = f64::from(goal.radius);
    for _ in 0..8 {
        let [x, z] = [creature.home[0] + dice.between(-radius, radius), creature.home[2] + dice.between(-radius, radius)];
        let Some(spot) = perch_at(goal, senses, cell([x, from[1], z])) else { continue };
        let above = [spot[0], spot[1] + APPROACH, spot[2]];
        if flight::fits(senses, flyer, spot) && flight::open_line(senses, flyer, from, above) && flight::open_line(senses, flyer, above, spot) {
            points.extend([above, spot]);
            let plan = Plan { lands: true, ..Plan::go(Gait::Fly, speed, 0.0, points) };
            let seconds = creature.seconds(&plan);
            return Some(Start::lasting(plan, seconds));
        }
    }
    None
}

/// The feet point on top of the highest block of its goal's kind in the column around `at`, with open air above.
fn perch_at(goal: &Perch, senses: &impl Senses, at: [i32; 3]) -> Option<[f64; 3]> {
    let [x, y, z] = at;
    let top = (-BELOW..=ABOVE).rev().map(|dy| [x, y + dy, z]).find(|&block| senses.block(block) != Block::Open)?;
    let fits = senses.block(top) == Block::Solid && (goal.on.is_empty() || senses.variant(top).is_some_and(|variant| goal.on.contains(variant)));
    fits.then(|| [f64::from(x) + 0.5, f64::from(top[1] + 1), f64::from(z) + 0.5])
}
