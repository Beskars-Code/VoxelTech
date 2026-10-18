//! Flying through a few spots in the air near home, taking off first when on the ground.

use content::FlyAround;
use movement::Gait;

use super::Start;
use crate::dice::Dice;
use crate::flight;
use crate::plan::Plan;
use crate::senses::Senses;
use crate::think::Creature;

/// How high it rises straight up when it takes off, in blocks.
const TAKE_OFF: f64 = 1.2;

pub(super) fn start(goal: &FlyAround, senses: &impl Senses, creature: &Creature, dice: &mut Dice) -> Option<Start> {
    let speed = creature.fly_speed()? * f64::from(goal.speed);
    let flyer = creature.flyer();
    let mut points = vec![creature.at.position];
    if !creature.at.flying {
        points.push(take_off(senses, creature)?);
    }
    let height = goal.height.map(f64::from);
    for _ in 0..goal.stops {
        let from = *points.last().expect("starts with one");
        let Some(next) = flight::spot(senses, flyer, dice, from, creature.home, f64::from(goal.radius), height) else { break };
        points.push(next);
    }
    if points.len() < 2 + usize::from(!creature.at.flying) {
        return None;
    }
    let plan = Plan::go(Gait::Fly, speed, 0.0, points);
    let seconds = creature.seconds(&plan);
    Some(Start::lasting(plan, seconds))
}

/// The spot straight above it where a take-off leads; None when something is in the way.
pub(super) fn take_off(senses: &impl Senses, creature: &Creature) -> Option<[f64; 3]> {
    let [x, y, z] = creature.at.position;
    let up = [x, y + TAKE_OFF, z];
    flight::open_line(senses, creature.flyer(), creature.at.position, up).then_some(up)
}
