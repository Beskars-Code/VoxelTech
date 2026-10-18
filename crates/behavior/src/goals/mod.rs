//! Goals: what a creature does when nothing troubles it, one file each. Its
//! file lists them with weights; each time it finishes one it picks another at
//! random by weight, among those it can start where it is. A new goal is a
//! variant of `content::Goal`, a file here, and its line in `start`.

mod fly_around;
mod graze;
mod idle;
mod look_around;
mod perch;
mod sit;
mod wander;

use content::Goal;

use crate::dice::Dice;
use crate::mind::Mind;
use crate::plan::Plan;
use crate::senses::Senses;
use crate::think::{Creature, Thought};

/// A goal starting: its plan, how long it lasts, and when to think before that (look around, notice players).
pub(crate) struct Start {
    pub plan: Plan,
    pub seconds: f64,
    pub think_in: Option<f64>,
}

impl Start {
    pub(crate) fn lasting(plan: Plan, seconds: f64) -> Self {
        Self { plan, seconds, think_in: None }
    }
}

/// How long it waits when no goal can start where it is.
const NOTHING_TO_DO: f64 = 2.0;
/// Aggressive creatures look for players this often, whatever they do.
const WATCH_EVERY: f64 = 1.0;

/// Starts `goal` here, or None when it cannot (eating where there is nothing to eat).
fn start(goal: &Goal, senses: &impl Senses, creature: &Creature, dice: &mut Dice) -> Option<Start> {
    match goal {
        Goal::Idle(goal) => idle::start(goal, creature, dice),
        Goal::LookAround(goal) => look_around::start(goal, senses, creature, dice),
        Goal::Wander(goal) => wander::start(goal, senses, creature, dice),
        Goal::Graze(goal) => graze::start(goal, senses, creature, dice),
        Goal::Sit(goal) => sit::start(goal, creature, dice),
        Goal::FlyAround(goal) => fly_around::start(goal, senses, creature, dice),
        Goal::Perch(goal) => perch::start(goal, senses, creature, dice),
    }
    .map(|start| Start { seconds: start.seconds.max(0.1), ..start })
}

/// Whether `name` is one of the creature's own goals (not a reaction such as fleeing).
pub(crate) fn is_goal(creature: &Creature, name: &str) -> bool {
    creature.life.goals.iter().any(|goal| goal.name() == name)
}

/// Picks a new goal by weight, trying the others when one cannot start here.
pub(crate) fn pick(senses: &impl Senses, creature: &Creature, mind: &mut Mind, now: f64, dice: &mut Dice) -> Thought {
    let goals = &creature.life.goals;
    let mut weights: Vec<f64> = goals.iter().map(|goal| f64::from(goal.weight())).collect();
    while let Some(index) = dice.weighted(&weights) {
        weights[index] = 0.0;
        if let Some(start) = start(&goals[index], senses, creature, dice) {
            mind.goal = goals[index].name().to_string();
            mind.until = now + start.seconds;
            let think_in = watched(creature, start.think_in.unwrap_or(start.seconds));
            return Thought::new(start.plan, think_in);
        }
    }
    mind.goal = "idle".to_string();
    mind.until = now + NOTHING_TO_DO;
    Thought::new(Plan::stay(creature.at.position, creature.at.flying, creature.yaw), NOTHING_TO_DO)
}

/// Goes on with the goal it is doing.
pub(crate) fn carry_on(senses: &impl Senses, creature: &Creature, mind: &mut Mind, now: f64, dice: &mut Dice) -> Thought {
    let left = mind.until - now;
    if let Some(Goal::LookAround(goal)) = creature.life.goals.iter().find(|goal| goal.name() == mind.goal) {
        return look_around::carry_on(goal, senses, creature, left, dice);
    }
    Thought::wait(watched(creature, left))
}

/// An aggressive creature thinks at least every `WATCH_EVERY`, so it notices players.
fn watched(creature: &Creature, seconds: f64) -> f64 {
    if creature.life.temperament == content::Temperament::Aggressive { seconds.min(WATCH_EVERY) } else { seconds }
}
