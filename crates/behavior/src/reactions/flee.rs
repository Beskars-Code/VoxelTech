//! Running from a player: along the ground, or away through the air for creatures that fly.

use movement::Gait;

use crate::dice::Dice;
use crate::flight;
use crate::path::{self, Away};
use crate::plan::Plan;
use crate::senses::{Seen, Senses};
use crate::think::{Creature, Thought};

/// How far it runs from the player, in blocks, and how often it looks for a new way out while running.
const FAR_ENOUGH: f64 = 12.0;
const RUN_AGAIN: f64 = 1.5;
/// A flying creature flees this high above the ground, in blocks.
const FLEE_HEIGHT: [f64; 2] = [4.0, 8.0];

pub(super) fn think(senses: &impl Senses, creature: &Creature, player: &Seen, dice: &mut Dice) -> Thought {
    if !creature.at.arrived && creature.at.velocity != [0.0; 3] {
        return Thought::wait(RUN_AGAIN.min(0.5));
    }
    if let Some(speed) = creature.fly_speed()
        && let Some(plan) = fly_away(senses, creature, player, speed, dice)
    {
        let seconds = creature.seconds(&plan);
        return Thought::new(plan, seconds.min(RUN_AGAIN));
    }
    let walker = creature.walker();
    let from = path::start(senses, walker, creature.at.position);
    let route = path::search(senses, walker, from, &Away { from: player.feet, distance: FAR_ENOUGH });
    match creature.along(&route, true, 1.0) {
        Some(plan) => {
            let seconds = creature.seconds(&plan);
            Thought::new(plan, seconds.min(RUN_AGAIN))
        }
        None => Thought::wait(RUN_AGAIN),
    }
}

/// A flight up and away from the player.
fn fly_away(senses: &impl Senses, creature: &Creature, player: &Seen, speed: f64, dice: &mut Dice) -> Option<Plan> {
    let at = creature.at.position;
    let [east, south] = [at[0] - player.feet[0], at[2] - player.feet[2]];
    let length = (east * east + south * south).sqrt().max(1e-3);
    let away = [at[0] + east / length * FAR_ENOUGH, at[1], at[2] + south / length * FAR_ENOUGH];
    let flyer = creature.flyer();
    let mut points = vec![at];
    if !creature.at.flying {
        let up = [at[0], at[1] + 1.2, at[2]];
        flight::open_line(senses, flyer, at, up).then_some(())?;
        points.push(up);
    }
    let from = *points.last().expect("starts with one");
    let spot = flight::spot(senses, flyer, dice, from, away, 3.0, FLEE_HEIGHT)?;
    points.push(spot);
    Some(Plan::go(Gait::Fly, speed, 0.0, points))
}
