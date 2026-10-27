//! Creatures thinking: a timer runs every fifth of a second and lets each
//! creature due to think decide what it does next (`crates/behavior`), then
//! stores its new route and mind. Only creatures near an online player think,
//! like Minecraft's simulation distance; the rest stand where they are. A
//! calm creature thinks every few seconds and writes only when it changes its
//! mind, so the timer costs little while nothing happens.

use std::collections::{HashMap, HashSet};
use std::time::Duration;

use behavior::{Creature, Dice, Mind, Thought};
use content::{EntityType, Life};
use spacetimedb::{Identity, ReducerContext, ScheduleAt, Table, TimeDuration, Timestamp};

use super::mind::{CreatureMind, creature_mind};
use super::route::{CreatureRoute, creature_route, identity_of, player_id};
use super::senses::{Palette, WorldSenses};
use super::{creature, forget};
use crate::definitions::content;
use crate::players::hurt_player;
use crate::sky::utc;
use crate::world::{is_getting_new_map, world_type_of};
use crate::world_items::spawn_loot;

/// How often the timer runs, and the most creatures that think in one run.
const EVERY: Duration = Duration::from_millis(200);
const MOST_PER_RUN: usize = 64;
/// Creatures farther than this from every online player in their world, in blocks across, do not think.
const SIMULATED: f64 = 96.0;
/// How long a creature far from everyone waits before it looks again, in seconds.
const ASLEEP: f64 = 15.0;
/// How long a creature with no life (its kind lost its `life` section) waits, in seconds.
const LIFELESS: f64 = 60.0;

/// Only the server reads it.
#[spacetimedb::table(accessor = think_timer, scheduled(think_creatures))]
pub struct ThinkTimer {
    #[primary_key]
    #[auto_inc]
    scheduled_id: u64,
    scheduled_at: ScheduleAt,
}

/// Starts the timer unless it runs already. Its row survives a server restart.
pub fn keep_thinking(ctx: &ReducerContext) {
    if ctx.db.think_timer().count() == 0 {
        ctx.db.think_timer().insert(ThinkTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Interval(TimeDuration::from(EVERY)) });
    }
}

/// Lets every creature due to think decide what it does next. Only the server's scheduler calls it.
#[spacetimedb::reducer]
pub fn think_creatures(ctx: &ReducerContext, _timer: ThinkTimer) -> Result<(), String> {
    if ctx.sender() != ctx.database_identity() {
        return Err("only the server runs creatures".to_string());
    }
    let now = ctx.timestamp;
    let due: Vec<CreatureMind> = ctx.db.creature_mind().think_at().filter(i64::MIN..=now.to_micros_since_unix_epoch()).take(MOST_PER_RUN).collect();
    if due.is_empty() {
        return Ok(());
    }
    let palette = Palette::new(ctx);
    let mut worlds: HashMap<u32, WorldSenses> = HashMap::new();
    let mut dice = Dice::new(ctx.random());
    // Players who died this run are back at spawn: the positions the senses hold for them are old.
    let mut dead = HashSet::new();
    for row in due {
        let senses = worlds.entry(row.world_id).or_insert_with(|| WorldSenses::new(ctx, row.world_id, &palette));
        live(ctx, senses, row, now, &mut dice, &mut dead);
    }
    Ok(())
}

/// One creature's thought.
fn live(ctx: &ReducerContext, senses: &WorldSenses, row: CreatureMind, now: Timestamp, dice: &mut Dice, dead: &mut HashSet<Identity>) {
    let id = row.creature_id;
    let (Some(creature), Some(route)) = (ctx.db.creature().id().find(id), ctx.db.creature_route().creature_id().find(id)) else {
        forget(ctx, id);
        return;
    };
    // It died a moment ago and has fallen over: now it goes, and its drops fall where it lies.
    if route.dying {
        leave_drops(ctx, creature.world_id, &creature.entity, &route, now);
        forget(ctx, id);
        return;
    }
    // While its world gets a new map, its land is going: it waits.
    if is_getting_new_map(ctx, row.world_id) {
        let mind = row.mind();
        ctx.db.creature_mind().creature_id().update(row.with(&mind, now, ASLEEP));
        return;
    }
    let (Some((entity, life)), Ok(world_type)) = (living(&creature.entity), world_type_of(ctx, row.world_id)) else {
        let mind = row.mind();
        ctx.db.creature_mind().creature_id().update(row.with(&mind, now, LIFELESS));
        return;
    };
    let at = route.sample(entity, &world_type.physics, now);
    if !near_a_player(senses, at.position) {
        let mind = row.mind();
        ctx.db.creature_mind().creature_id().update(row.with(&mind, now, ASLEEP));
        return;
    }
    let brain = Creature {
        entity,
        life,
        physics: &world_type.physics,
        home: [creature.x, creature.y, creature.z],
        at,
        heading_to: route.end(),
        yaw: route.yaw,
        watching: route.watching.map(player_id),
    };
    let mut mind = row.mind();
    let thought = behavior::think(senses, &brain, &mut mind, utc(now), dice);
    apply(ctx, row, route, &mind, thought, now, dead);
}

/// Rolls what a dead creature's kind drops (its `life.drops`) and lets it fall where the creature lies.
fn leave_drops(ctx: &ReducerContext, world_id: u32, kind: &str, route: &CreatureRoute, now: Timestamp) {
    let (Some((entity, life)), Ok(world_type)) = (living(kind), world_type_of(ctx, world_id)) else { return };
    let at = route.sample(entity, &world_type.physics, now).position;
    spawn_loot(ctx, world_id, at, &life.drops);
}

/// Stores what a creature decided: its new route, the bite it gave (unless that player died earlier in this call,
/// listed in `dead`), its mind.
pub(super) fn apply(ctx: &ReducerContext, row: CreatureMind, mut route: CreatureRoute, mind: &Mind, thought: Thought, now: Timestamp, dead: &mut HashSet<Identity>) {
    let mut moved = false;
    if let Some(plan) = &thought.plan {
        route = route.follow(plan, now);
        moved = true;
    }
    if let Some((player, damage)) = thought.bite
        && !dead.contains(&identity_of(player))
    {
        route.bites = route.bites.wrapping_add(1);
        moved = true;
        if hurt_player(ctx, identity_of(player), damage) {
            dead.insert(identity_of(player));
        }
    }
    if moved {
        ctx.db.creature_route().creature_id().update(route);
    }
    ctx.db.creature_mind().creature_id().update(row.with(mind, now, thought.think_in));
}

/// The kind of creature an entity ID names, when it lives by itself.
pub(super) fn living(entity: &str) -> Option<(&'static EntityType, &'static Life)> {
    let entity = content().entity(entity)?;
    Some((entity, entity.life.as_ref()?))
}

fn near_a_player(senses: &WorldSenses, at: [f64; 3]) -> bool {
    use behavior::Senses;
    senses.players().iter().any(|player| {
        let [east, south] = [player.feet[0] - at[0], player.feet[2] - at[2]];
        east * east + south * south <= SIMULATED * SIMULATED
    })
}
