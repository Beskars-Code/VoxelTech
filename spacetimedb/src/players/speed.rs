//! How far a player may move between two position reports: as far as they
//! could walk (or fly, when they may) and jump in that time; falling is never
//! limited. The server does not run movement yet, so this keeps a modified
//! game from moving itself across the world, and from making the world
//! generator fill land far away.

use content::Movement;
use spacetimedb::{Identity, ReducerContext, Table, Timestamp};

use super::abilities_of;
use super::location::PlayerLocation;
use crate::definitions::content;
use crate::world::spawn_of;

/// When each player last reported their position since they joined or the server
/// last moved them, and how far they may still move. Only the server reads it.
#[spacetimedb::table(accessor = last_report)]
pub struct LastReport {
    #[primary_key]
    pub identity: Identity,
    pub at: Timestamp,
    /// Blocks the player may still move across and up: earned with time (at most a
    /// couple of seconds' worth) and spent by moving, so sending reports faster gains nothing.
    #[default(0.0)]
    pub across: f64,
    #[default(0.0)]
    pub up: f64,
}

/// The most time that earns movement, so going quiet buys no long jump.
const MOST_SECONDS: f64 = 2.0;
/// Room for uneven report timing, as a share of the speed and in blocks (a late report, a step up).
const SPEED_ROOM: f64 = 1.25;
const DISTANCE_ROOM: f64 = 1.5;
/// How far from the world's spawn a new player's first report may be, in blocks.
const SPAWN_ROOM: f64 = 4.0;

/// The next report is the first since joining or a server move: it may be where the
/// game put the player or straight above it (lifted out of the ground), nowhere else.
pub fn forget_last_report(ctx: &ReducerContext, identity: Identity) {
    ctx.db.last_report().identity().delete(identity);
}

/// Starts counting from now, with a little room to move.
pub fn start_counting(ctx: &ReducerContext, identity: Identity) {
    save(ctx, LastReport { identity, at: ctx.timestamp, across: DISTANCE_ROOM, up: DISTANCE_ROOM });
}

/// Whether the player could have got from their last location to `to`: spends
/// their allowance, earned since their last report.
pub fn within_reach(ctx: &ReducerContext, from: &PlayerLocation, to: [f64; 3]) -> bool {
    let moved_across = (to[0] - from.x).hypot(to[2] - from.z);
    let Some(last) = ctx.db.last_report().identity().find(from.identity) else {
        start_counting(ctx, from.identity);
        return moved_across <= DISTANCE_ROOM;
    };
    let seconds = ctx.timestamp.duration_since(last.at).map_or(0.0, |gap| gap.as_secs_f64());
    let (across_speed, up_speed) = top_speeds(ctx, from.identity);
    let across = earn(last.across, across_speed, seconds) - moved_across;
    let up = earn(last.up, up_speed, seconds) - (to[1] - from.y).max(0.0);
    save(ctx, LastReport { identity: from.identity, at: ctx.timestamp, across: across.max(0.0), up: up.max(0.0) });
    across >= 0.0 && up >= 0.0
}

/// An allowance after `seconds` more at `speed`, up to MOST_SECONDS' worth plus room.
fn earn(left: f64, speed: f64, seconds: f64) -> f64 {
    let most = speed * SPEED_ROOM * MOST_SECONDS + DISTANCE_ROOM;
    (left + speed * SPEED_ROOM * seconds).min(most)
}

fn save(ctx: &ReducerContext, report: LastReport) {
    if ctx.db.last_report().identity().find(report.identity).is_some() {
        ctx.db.last_report().identity().update(report);
    } else {
        ctx.db.last_report().insert(report);
    }
}

/// Whether a new player's first report is where new players arrive: the world's spawn.
pub fn at_spawn(ctx: &ReducerContext, world_id: u32, [x, _, z]: [f64; 3]) -> bool {
    spawn_of(ctx, world_id).is_some_and(|(spawn_x, spawn_z)| (x - spawn_x as f64 - 0.5).hypot(z - spawn_z as f64 - 0.5) <= SPAWN_ROOM)
}

/// The fastest the player can go across and up, in blocks per second.
fn top_speeds(ctx: &ReducerContext, identity: Identity) -> (f64, f64) {
    let Movement::Walk(walk) = content().player_entity().movement;
    let (speed, jump) = (f64::from(walk.speed.max(walk.ground_speed(true))), f64::from(walk.jump_speed));
    match walk.fly_speed.filter(|_| abilities_of(ctx, identity).can_fly) {
        Some(fly) => (speed.max(f64::from(fly)), jump.max(f64::from(fly))),
        None => (speed, jump),
    }
}
