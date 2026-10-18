//! One thought: what a creature does next. Its feelings toward players come
//! first (`reactions`), then the goal it is doing, then a new goal (`goals`).

use content::{EntityType, Life, Movement, Physics, Walk};
use movement::{Gait, Sample};

use crate::dice::Dice;
use crate::flight::{self, Flyer};
use crate::mind::Mind;
use crate::path::{self, Walker};
use crate::plan::Plan;
use crate::senses::{Block, PlayerId, Senses};
use crate::{goals, reactions};

/// A creature as it thinks: what kind it is and where it is now.
pub struct Creature<'a> {
    pub entity: &'a EntityType,
    pub life: &'a Life,
    pub physics: &'a Physics,
    /// Where it was born: it wanders near it.
    pub home: [f64; 3],
    /// Where it is now on its route.
    pub at: Sample,
    /// The end of its route, the way it faces there, and the player it watches there.
    pub heading_to: [f64; 3],
    pub yaw: f32,
    pub watching: Option<PlayerId>,
}

/// What a creature decided.
#[derive(Debug)]
pub struct Thought {
    /// Its new plan; None keeps the one it has.
    pub plan: Option<Plan>,
    /// Seconds until it thinks again.
    pub think_in: f64,
    /// A player it bites now, and how much health that takes.
    pub bite: Option<(PlayerId, f32)>,
}

impl Thought {
    pub(crate) fn new(plan: Plan, think_in: f64) -> Self {
        Self { plan: Some(plan), think_in, bite: None }
    }

    pub(crate) fn wait(think_in: f64) -> Self {
        Self { plan: None, think_in, bite: None }
    }
}

/// How far up a creature inside a solid block looks for room, in blocks.
const CLIMB_OUT: i32 = 16;

/// The longest a creature goes without thinking.
const LONGEST_THOUGHT: f64 = 8.0;

/// What the creature does next, `now` seconds (UTC). It changes `mind`; the caller stores both.
pub fn think(senses: &impl Senses, creature: &Creature, mind: &mut Mind, now: f64, dice: &mut Dice) -> Thought {
    let mut thought = decide(senses, creature, mind, now, dice);
    thought.think_in = thought.think_in.clamp(0.1, LONGEST_THOUGHT);
    thought
}

fn decide(senses: &impl Senses, creature: &Creature, mind: &mut Mind, now: f64, dice: &mut Dice) -> Thought {
    if let Some(thought) = fall(senses, creature, mind, now) {
        return thought;
    }
    reactions::settle(senses, creature, mind, now);
    if let Some(thought) = reactions::react(senses, creature, mind, now, dice) {
        return thought;
    }
    if mind.until > now && goals::is_goal(creature, &mind.goal) {
        return goals::carry_on(senses, creature, mind, now, dice);
    }
    goals::pick(senses, creature, mind, now, dice)
}

/// Falls to the ground when it stands on nothing (the block under it broke), and climbs out when it is inside a solid
/// block (land stored again around it).
fn fall(senses: &impl Senses, creature: &Creature, mind: &mut Mind, now: f64) -> Option<Thought> {
    let at = creature.at;
    if at.flying || !at.arrived {
        return None;
    }
    let [x, y, z] = at.position;
    let feet = path::cell([x, y + 0.01, z]);
    if senses.block(feet) == Block::Solid {
        let out = path::standing_near(senses, creature.walker(), feet, CLIMB_OUT, 0)?;
        let plan = Plan::stay(path::center(out), false, creature.yaw);
        mind.goal = "fall".to_string();
        mind.until = now;
        return Some(Thought::new(plan, 0.2));
    }
    let below = path::cell([x, y - 0.05, z]);
    if senses.block(below) != Block::Open {
        return None;
    }
    let ground = flight::ground_under(senses, [x, y, z])?;
    let plan = Plan::go(Gait::Walk, 1.0, 0.0, vec![at.position, [x, ground, z]]);
    mind.goal = "fall".to_string();
    let seconds = creature.seconds(&plan);
    mind.until = now + seconds;
    Some(Thought::new(Plan { yaw: creature.yaw, ..plan }, seconds))
}

impl Creature<'_> {
    pub(crate) fn walk(&self) -> &Walk {
        let Movement::Walk(walk) = &self.entity.movement;
        walk
    }

    pub(crate) fn walker(&self) -> Walker {
        Walker::of(&self.entity.body)
    }

    pub(crate) fn flyer(&self) -> Flyer {
        Flyer::of(&self.entity.body)
    }

    pub(crate) fn fly_speed(&self) -> Option<f64> {
        self.walk().fly_speed.map(f64::from)
    }

    pub(crate) fn eyes(&self) -> [f64; 3] {
        let [x, y, z] = self.at.position;
        [x, y + f64::from(self.entity.body.eye_height), z]
    }

    /// Seconds a plan takes it.
    pub(crate) fn seconds(&self, plan: &Plan) -> f64 {
        movement::duration(&plan.route(), self.walk(), self.physics)
    }

    /// A plan along a ground path (blocks, its own first), walking or hopping: at its run speed when `fast`, else
    /// at its walk speed times `share`. None when the path goes nowhere.
    pub(crate) fn along(&self, path: &[[i32; 3]], fast: bool, share: f64) -> Option<Plan> {
        if path.len() < 2 {
            return None;
        }
        let walk = self.walk();
        let speed = if fast { f64::from(walk.ground_speed(true)) } else { f64::from(walk.speed) * share };
        let (gait, rest, mut points) = match walk.hops {
            Some(hops) => (Gait::Hop, f64::from(hops.rest) * if fast { 0.2 } else { 1.0 }, path::hops(path, f64::from(hops.length))),
            None => (Gait::Walk, 0.0, path::corners(path)),
        };
        // Start where it is, not at the middle of its block.
        points[0] = self.at.position;
        points.truncate(MOST_POINTS);
        Some(Plan::go(gait, speed, rest, points))
    }
}

/// The most points a route holds, so a plan stays small to store and send.
pub(crate) const MOST_POINTS: usize = 24;
