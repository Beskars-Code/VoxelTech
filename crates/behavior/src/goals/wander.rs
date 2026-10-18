//! Walking (or hopping) to a spot near home: back toward home when it strayed farther.

use content::Wander;

use super::Start;
use crate::dice::Dice;
use crate::path::{self, Toward, cell};
use crate::senses::Senses;
use crate::think::Creature;

/// It rests this long once there, in seconds, before it picks what to do next.
const PAUSE: f64 = 0.4;

pub(super) fn start(goal: &Wander, senses: &impl Senses, creature: &Creature, dice: &mut Dice) -> Option<Start> {
    if creature.at.flying {
        return None;
    }
    let walker = creature.walker();
    let radius = f64::from(goal.radius);
    let [x, _, z] = creature.at.position;
    let home = creature.home;
    let strayed = ((x - home[0]) * (x - home[0]) + (z - home[2]) * (z - home[2])).sqrt() > radius;
    let around = if strayed { home } else { creature.at.position };
    let reach = if strayed { radius / 2.0 } else { radius.min(8.0) };
    let from = path::start(senses, walker, creature.at.position);
    for _ in 0..3 {
        let to = cell([around[0] + dice.between(-reach, reach), creature.at.position[1].max(home[1]), around[2] + dice.between(-reach, reach)]);
        let Some(to) = path::standing_near(senses, walker, to, 4, 8) else { continue };
        let route = path::search(senses, walker, from, &Toward { to, near: 0.0 });
        if let Some(plan) = creature.along(&route, false, f64::from(goal.speed)) {
            let seconds = creature.seconds(&plan) + PAUSE;
            return Some(Start::lasting(plan, seconds));
        }
    }
    None
}
