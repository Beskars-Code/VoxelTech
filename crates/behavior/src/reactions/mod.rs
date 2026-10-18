//! How a creature treats players, from its temperament: a passive one runs
//! from whoever hurts it, a neutral one fights back, an aggressive one also
//! hunts the players it sees. Players in creative or god mode cannot be hurt,
//! so creatures never go for them (a hit from one scares even a fighter off),
//! and invisible players go unnoticed. A new temperament is a variant of
//! `content::Temperament` and its lines in `settle` and `hurt`.

mod fight;
mod flee;

use content::Temperament;
use movement::Gait;

use crate::dice::Dice;
use crate::flight;
use crate::mind::{Feeling, Mind};
use crate::path::{self, cell};
use crate::plan::{Plan, yaw_toward};
use crate::senses::{Block, PlayerId, Seen, Senses};
use crate::think::{Creature, Thought};

/// Seconds it stays afraid after a hit, angry after one, and keeps hunting a player it lost sight of.
const FEAR: f64 = 6.0;
const GRUDGE: f64 = 20.0;
const HUNT: f64 = 6.0;
/// After a hit it cannot be hurt again for this many seconds (as in Minecraft), so a flurry of clicks counts once.
const UNHURT: f64 = 0.5;
/// How far a hit knocks it back, in blocks.
const KNOCK_BACK: f64 = 0.7;
/// An aggressive creature keeps hunting a player it sees up to this many times its sight.
const HUNT_REACH: f64 = 1.5;

/// A player hit a creature.
pub struct Hurt {
    /// It was knocked back (or died where it stood).
    pub thought: Thought,
    /// Its health ran out.
    pub died: bool,
}

/// `by` hit the creature for `damage`. None when it cannot be hurt again yet.
pub fn hurt(senses: &impl Senses, creature: &Creature, mind: &mut Mind, by: &Seen, damage: f32, now: f64) -> Option<Hurt> {
    if now - mind.hurt_at < UNHURT {
        return None;
    }
    mind.hurt_at = now;
    mind.health -= damage;
    if mind.health <= 0.0 {
        return Some(Hurt { thought: Thought::new(drop_dead(senses, creature), 1.0), died: true });
    }
    let fights = creature.life.temperament != Temperament::Passive && creature.life.attack.is_some() && by.hurtable;
    mind.feeling = if fights { Feeling::Angry { at: by.id, until: now + GRUDGE } } else { Feeling::Afraid { of: by.id, until: now + FEAR } };
    let plan = knock_back(senses, creature, by.feet);
    let seconds = creature.seconds(&plan);
    mind.goal = "hurt".to_string();
    mind.until = now + seconds;
    Some(Hurt { thought: Thought::new(plan, seconds), died: false })
}

/// Where it lies once dead: where it stood, or on the ground under it when it flew.
fn drop_dead(senses: &impl Senses, creature: &Creature) -> Plan {
    let [x, y, z] = creature.at.position;
    match flight::ground_under(senses, [x, y, z]).filter(|ground| *ground < y - 0.05) {
        Some(ground) => Plan { yaw: creature.yaw, ..Plan::go(Gait::Walk, 1.0, 0.0, vec![[x, y, z], [x, ground, z]]) },
        None => Plan::stay([x, y, z], false, creature.yaw),
    }
}

/// A little hop away from `from`, when there is room.
fn knock_back(senses: &impl Senses, creature: &Creature, from: [f64; 3]) -> Plan {
    let at = creature.at.position;
    let [east, south] = [at[0] - from[0], at[2] - from[2]];
    let length = (east * east + south * south).sqrt().max(1e-3);
    let to = [at[0] + east / length * KNOCK_BACK, at[1], at[2] + south / length * KNOCK_BACK];
    let landing = path::standing_near(senses, creature.walker(), cell([to[0], to[1] + 0.01, to[2]]), 0, 1);
    let yaw = yaw_toward(at, from);
    match landing {
        Some(block) if !creature.at.flying => {
            Plan { yaw, ..Plan::go(Gait::Hop, 1.0, 0.0, vec![at, [to[0], f64::from(block[1]), to[2]]]) }
        }
        _ => Plan::stay(at, creature.at.flying, yaw),
    }
}

/// Its feelings, brought up to date: a fear or grudge runs out, goes when the player leaves (or can no longer be
/// hurt, for a grudge), and an aggressive creature takes against the players it sees.
pub(crate) fn settle(senses: &impl Senses, creature: &Creature, mind: &mut Mind, now: f64) {
    let aggressive = creature.life.temperament == Temperament::Aggressive;
    let sight = f64::from(creature.life.sight);
    mind.feeling = match mind.feeling {
        Feeling::Afraid { of, until } if until > now && find(senses, of).is_some() => mind.feeling,
        Feeling::Angry { at, until } => match find(senses, at) {
            Some(player) if player.hurtable && aggressive && sees(senses, creature, player, sight * HUNT_REACH) => {
                Feeling::Angry { at, until: (now + HUNT).max(until) }
            }
            Some(player) if player.hurtable && until > now => mind.feeling,
            _ => Feeling::Calm,
        },
        _ => Feeling::Calm,
    };
    if mind.feeling == Feeling::Calm && aggressive && creature.life.attack.is_some() {
        let prey = senses.players().iter().filter(|player| player.hurtable && player.noticed).filter(|player| sees(senses, creature, player, sight));
        if let Some(player) = prey.min_by(|a, b| distance(creature.at.position, a.feet).total_cmp(&distance(creature.at.position, b.feet))) {
            mind.feeling = Feeling::Angry { at: player.id, until: now + HUNT };
        }
    }
}

/// Runs or fights while it feels like it; None when it is calm.
pub(crate) fn react(senses: &impl Senses, creature: &Creature, mind: &mut Mind, now: f64, dice: &mut Dice) -> Option<Thought> {
    let (goal, thought) = match mind.feeling {
        Feeling::Calm => return None,
        Feeling::Afraid { of, until } => {
            mind.until = until;
            ("flee", flee::think(senses, creature, find(senses, of)?, dice))
        }
        Feeling::Angry { at, until } => {
            mind.until = until;
            ("fight", fight::think(senses, creature, mind, find(senses, at)?, now))
        }
    };
    mind.goal = goal.to_string();
    Some(thought)
}

/// The nearest player it notices within `range` blocks, seen or not.
pub(crate) fn nearest_noticed<'a>(senses: &'a impl Senses, creature: &Creature, range: f64) -> Option<&'a Seen> {
    let at = creature.at.position;
    senses
        .players()
        .iter()
        .filter(|player| player.noticed && distance(at, player.feet) <= range)
        .min_by(|a, b| distance(at, a.feet).total_cmp(&distance(at, b.feet)))
}

fn find(senses: &impl Senses, id: PlayerId) -> Option<&Seen> {
    senses.players().iter().find(|player| player.id == id)
}

/// Whether it sees the player: noticed, within `range` blocks, nothing solid between its eyes and theirs.
fn sees(senses: &impl Senses, creature: &Creature, player: &Seen, range: f64) -> bool {
    if !player.noticed || distance(creature.at.position, player.feet) > range {
        return false;
    }
    let (from, to) = (creature.eyes(), player.eyes());
    let offset = [to[0] - from[0], to[1] - from[1], to[2] - from[2]];
    let steps = (distance(from, to) * 2.0).ceil().max(1.0) as usize;
    (1..steps).all(|step| {
        let share = step as f64 / steps as f64;
        senses.block(cell([from[0] + offset[0] * share, from[1] + offset[1] * share, from[2] + offset[2] * share])) != Block::Solid
    })
}

pub(crate) fn distance(a: [f64; 3], b: [f64; 3]) -> f64 {
    let offset = [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
    (offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]).sqrt()
}
