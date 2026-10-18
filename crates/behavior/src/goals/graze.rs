//! Eating where it stands, on or in one of its goal's blocks (grass under a cow, a tuft at a rabbit's feet).

use content::Graze;

use super::Start;
use crate::dice::Dice;
use crate::path::cell;
use crate::plan::{Plan, action};
use crate::senses::Senses;
use crate::think::Creature;

pub(super) fn start(goal: &Graze, senses: &impl Senses, creature: &Creature, dice: &mut Dice) -> Option<Start> {
    if creature.at.flying {
        return None;
    }
    let [x, y, z] = cell([creature.at.position[0], creature.at.position[1] + 0.01, creature.at.position[2]]);
    let food = [[x, y - 1, z], [x, y, z]].into_iter().any(|at| senses.variant(at).is_some_and(|variant| goal.on.contains(variant)));
    if !food {
        return None;
    }
    let [low, high] = goal.seconds.map(f64::from);
    let plan = Plan { actions: action("eat"), ..Plan::stay(creature.at.position, false, creature.yaw) };
    Some(Start::lasting(plan, dice.between(low, high)))
}
