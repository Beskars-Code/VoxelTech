//! Standing still a while, or hovering while flying.

use content::Idle;

use super::Start;
use crate::dice::Dice;
use crate::plan::Plan;
use crate::think::Creature;

pub(super) fn start(goal: &Idle, creature: &Creature, dice: &mut Dice) -> Option<Start> {
    let [low, high] = goal.seconds.map(f64::from);
    let plan = Plan::stay(creature.at.position, creature.at.flying, creature.yaw);
    Some(Start::lasting(plan, dice.between(low, high)))
}
