//! Sitting down a while.

use content::Sit;

use super::Start;
use crate::dice::Dice;
use crate::plan::{Plan, action};
use crate::think::Creature;

pub(super) fn start(goal: &Sit, creature: &Creature, dice: &mut Dice) -> Option<Start> {
    if creature.at.flying {
        return None;
    }
    let [low, high] = goal.seconds.map(f64::from);
    let plan = Plan { actions: action("sit"), ..Plan::stay(creature.at.position, false, creature.yaw) };
    Some(Start::lasting(plan, dice.between(low, high)))
}
