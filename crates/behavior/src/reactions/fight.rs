//! Going for a player: running at them along the ground and biting once in reach.

use super::distance;
use crate::mind::Mind;
use crate::path::{self, Toward, cell};
use crate::plan::{Plan, yaw_toward};
use crate::senses::{Seen, Senses};
use crate::think::{Creature, Thought};

/// How often it runs after a player again, and looks for its next bite, in seconds.
const CHASE_AGAIN: f64 = 0.4;
const BITE_AGAIN: f64 = 0.25;
/// How far above or below the player's feet it still reaches, in blocks.
const REACH_UP: f64 = 1.5;
/// A chase whose end is this close to the player still leads to them, in blocks.
const STILL_THERE: f64 = 1.8;

pub(super) fn think(senses: &impl Senses, creature: &Creature, mind: &mut Mind, player: &Seen, now: f64) -> Thought {
    let Some(attack) = creature.life.attack else { return Thought::wait(1.0) };
    let at = creature.at.position;
    let yaw = yaw_toward(at, player.feet);
    let across = {
        let [east, south] = [player.feet[0] - at[0], player.feet[2] - at[2]];
        (east * east + south * south).sqrt()
    };
    let gap = across - f64::from(creature.entity.body.width) / 2.0 - player.width / 2.0;
    if gap <= f64::from(attack.reach) && (player.feet[1] - at[1]).abs() <= REACH_UP {
        let mut thought = Thought::new(Plan { watching: Some(player.id), ..Plan::stay(at, creature.at.flying, yaw) }, BITE_AGAIN);
        let wait = f64::from(attack.every) - (now - mind.bit_at);
        if wait <= 0.0 {
            mind.bit_at = now;
            thought.bite = Some((player.id, attack.damage));
        } else {
            thought.think_in = wait.min(BITE_AGAIN);
        }
        // Standing in reach, already watching them: nothing new to send.
        if !creature.at.arrived || distance(creature.heading_to, at) > 0.3 || creature.watching != Some(player.id) {
            return thought;
        }
        return Thought { plan: None, ..thought };
    }
    let walker = creature.walker();
    let goal = cell([player.feet[0], player.feet[1] + 0.01, player.feet[2]]);
    // Still running to where the player stands: keep going.
    if !creature.at.arrived && distance(creature.heading_to, player.feet) <= STILL_THERE {
        return Thought::wait(CHASE_AGAIN);
    }
    let route = path::search(senses, walker, path::start(senses, walker, at), &Toward { to: goal, near: 1.0 });
    match creature.along(&route, true, 1.0) {
        Some(plan) => Thought::new(Plan { watching: Some(player.id), ..plan }, CHASE_AGAIN),
        None => Thought::new(Plan { watching: Some(player.id), ..Plan::stay(at, creature.at.flying, yaw) }, CHASE_AGAIN * 2.0),
    }
}
