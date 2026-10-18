//! Standing and looking at the nearest player it notices, or around when there is none.

use content::LookAround;

use super::Start;
use crate::dice::Dice;
use crate::plan::Plan;
use crate::reactions::nearest_noticed;
use crate::senses::Senses;
use crate::think::{Creature, Thought};

/// How often it looks again: at another player, or another way.
const LOOK_AGAIN: f64 = 1.5;
/// The most it turns at once looking around, in degrees.
const TURN: f64 = 70.0;

pub(super) fn start(goal: &LookAround, senses: &impl Senses, creature: &Creature, dice: &mut Dice) -> Option<Start> {
    let [low, high] = goal.seconds.map(f64::from);
    Some(Start { plan: look(senses, creature, dice), seconds: dice.between(low, high), think_in: Some(LOOK_AGAIN) })
}

pub(super) fn carry_on(_goal: &LookAround, senses: &impl Senses, creature: &Creature, left: f64, dice: &mut Dice) -> Thought {
    let plan = look(senses, creature, dice);
    let think_in = left.min(LOOK_AGAIN);
    // Only a change is worth sending: another player, or now and then another way.
    let changed = match plan.watching {
        Some(_) => plan.watching != creature.watching,
        None => creature.watching.is_some() || dice.unit() < 0.4,
    };
    if changed { Thought::new(plan, think_in) } else { Thought::wait(think_in) }
}

fn look(senses: &impl Senses, creature: &Creature, dice: &mut Dice) -> Plan {
    let mut plan = Plan::stay(creature.at.position, creature.at.flying, creature.yaw);
    match nearest_noticed(senses, creature, f64::from(creature.life.sight)) {
        Some(player) => plan.watching = Some(player.id),
        None => plan.yaw = (creature.yaw + dice.between(-TURN, TURN) as f32 + 180.0).rem_euclid(360.0) - 180.0,
    }
    plan
}
