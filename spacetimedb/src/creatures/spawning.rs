//! Creatures appearing by themselves: every two seconds, a few tries around
//! each online player put creatures 24 to 56 blocks away, where some
//! creature's spawn rules allow it (`crates/behavior` picks which), while each
//! category stays under its cap near that player. Creatures that appeared by
//! themselves go once no player is within 128 blocks, out of everyone's sight;
//! ones from spawn eggs stay.

use std::cell::RefCell;
use std::time::Duration;

use behavior::{Dice, Senses};
use content::{Category, ContentId};
use ::sky::SkyPlan;
use spacetimedb::{ReducerContext, ScheduleAt, Table, TimeDuration};
use worldgen::generate::{ClimatePlan, Palette as WorldPalette};

use super::mind::creature_mind;
use super::route::creature_route;
use super::senses::{Palette, WorldSenses};
use super::think::living;
use super::{MOST_PER_WORLD, add, creature, forget};
use crate::block_palette::block_palette;
use crate::definitions::content;
use crate::sky::{clock_offset, utc};
use crate::world::{is_getting_new_map, world, world_type_of};

const EVERY: Duration = Duration::from_secs(2);
/// Natural spawns stop at this many creatures in a world, leaving room for spawn eggs.
const MOST_NATURAL: usize = MOST_PER_WORLD * 3 / 5;
/// Creatures appear this far from a player, in blocks across, and count toward that player's caps this near.
const NEAREST: f64 = 24.0;
const FARTHEST: f64 = 56.0;
const AROUND: f64 = 64.0;
/// Natural creatures farther than this from every online player go.
const LEAVE_AT: f64 = 128.0;
/// Tries per player and category each run.
const TRIES: usize = 2;
/// How far above and below the player it looks for the ground, in blocks.
const LOOK_UP: i32 = 24;
const LOOK_DOWN: i32 = 40;

/// The most creatures of a category that appear around one player.
fn cap(category: Category) -> usize {
    match category {
        Category::Animal => 10,
        Category::Monster => 6,
        Category::Ambient => 8,
    }
}

/// Only the server reads it.
#[spacetimedb::table(accessor = spawn_timer, scheduled(spawn_creatures))]
pub struct SpawnTimer {
    #[primary_key]
    #[auto_inc]
    scheduled_id: u64,
    scheduled_at: ScheduleAt,
}

/// Starts the timer unless it runs already. Its row survives a server restart.
pub fn keep_spawning(ctx: &ReducerContext) {
    if ctx.db.spawn_timer().count() == 0 {
        ctx.db.spawn_timer().insert(SpawnTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Interval(TimeDuration::from(EVERY)) });
    }
}

/// Lets natural creatures far from everyone go and new ones appear around players. Only the server's scheduler calls it.
#[spacetimedb::reducer]
pub fn spawn_creatures(ctx: &ReducerContext, _timer: SpawnTimer) -> Result<(), String> {
    if ctx.sender() != ctx.database_identity() {
        return Err("only the server spawns creatures".to_string());
    }
    let palette = Palette::new(ctx);
    let mut dice = Dice::new(ctx.random());
    for world in ctx.db.world().iter() {
        if is_getting_new_map(ctx, world.id) {
            continue;
        }
        let senses = WorldSenses::new(ctx, world.id, &palette);
        leave_far(ctx, &senses, world.id);
        if !senses.players().is_empty() {
            spawn_around_players(ctx, &senses, world.id, &mut dice);
        }
    }
    Ok(())
}

/// Removes the creatures of a world that appeared by themselves and have no online player near.
fn leave_far(ctx: &ReducerContext, senses: &WorldSenses, world_id: u32) {
    let far: Vec<u64> = ctx
        .db
        .creature_route()
        .world_id()
        .filter(world_id)
        .filter(|route| !within(senses, route.end(), LEAVE_AT))
        .map(|route| route.creature_id)
        .filter(|&id| ctx.db.creature_mind().creature_id().find(id).is_some_and(|mind| mind.natural))
        .collect();
    for id in far {
        forget(ctx, id);
    }
}

fn spawn_around_players(ctx: &ReducerContext, senses: &WorldSenses, world_id: u32, dice: &mut Dice) {
    // Where each creature of the world is, and its category.
    let mut living_here: Vec<([f64; 3], Category)> = ctx
        .db
        .creature_route()
        .world_id()
        .filter(world_id)
        .filter_map(|route| {
            let creature = ctx.db.creature().id().find(route.creature_id)?;
            Some((route.end(), living(&creature.entity)?.1.category))
        })
        .collect();
    let night = is_night(ctx, world_id);
    let players: Vec<[f64; 3]> = senses.players().iter().map(|player| player.feet).collect();
    for feet in players {
        for category in Category::ALL {
            for _ in 0..TRIES {
                if living_here.len() >= MOST_NATURAL {
                    return;
                }
                let near = living_here.iter().filter(|(at, kind)| *kind == category && across(*at, feet) <= AROUND).count();
                if near >= cap(category) {
                    break;
                }
                let Some(spot) = pick_spot(senses, feet, dice) else { continue };
                let mut biome = || biome_at(ctx, world_id, spot);
                let Some(birth) = behavior::spawning::choose(content(), category, senses, spot, night, &mut biome, dice) else { continue };
                for at in birth.feet {
                    let yaw = dice.between(-180.0, 180.0) as f32;
                    if add(ctx, world_id, birth.entity, at, yaw, true).is_some() {
                        living_here.push((at, category));
                    }
                }
            }
        }
    }
}

/// A block at the ground's top, open above solid ground, 24 to 56 blocks across from `feet`.
fn pick_spot(senses: &WorldSenses, feet: [f64; 3], dice: &mut Dice) -> Option<[i32; 3]> {
    let (east, south) = loop {
        let offset = (dice.between(-FARTHEST, FARTHEST), dice.between(-FARTHEST, FARTHEST));
        if offset.0 * offset.0 + offset.1 * offset.1 >= NEAREST * NEAREST {
            break offset;
        }
    };
    let [x, z] = [(feet[0] + east).floor() as i32, (feet[2] + south).floor() as i32];
    let top = feet[1].floor() as i32 + LOOK_UP;
    (top - LOOK_UP - LOOK_DOWN..top)
        .rev()
        .find(|&y| senses.block([x, y - 1, z]) == behavior::Block::Solid && senses.block([x, y, z]) == behavior::Block::Open)
        .map(|y| [x, y, z])
}

fn within(senses: &WorldSenses, at: [f64; 3], distance: f64) -> bool {
    senses.players().iter().any(|player| across(player.feet, at) <= distance)
}

fn across(a: [f64; 3], b: [f64; 3]) -> f64 {
    let [east, south] = [a[0] - b[0], a[2] - b[2]];
    (east * east + south * south).sqrt()
}

/// Whether the sun is below the horizon in a world (never, for one with no day and night).
fn is_night(ctx: &ReducerContext, world_id: u32) -> bool {
    let Some(sky) = world_type_of(ctx, world_id).ok().and_then(|world| world.sky.as_ref()) else { return false };
    SkyPlan::new(sky).now(utc(ctx.timestamp), clock_offset(ctx, world_id)).sun[1] < 0.0
}

thread_local! {
    /// The climate map of the last world and seed asked about: costly to build, so it is kept.
    static CLIMATE: RefCell<Option<(u32, u64, ClimatePlan)>> = const { RefCell::new(None) };
}

/// The biome at a block, from the world generator's climate map.
fn biome_at(ctx: &ReducerContext, world_id: u32, [x, _, z]: [i32; 3]) -> Option<ContentId> {
    let world = ctx.db.world().id().find(world_id)?;
    let world_type = world_type_of(ctx, world_id).ok()?;
    CLIMATE.with_borrow_mut(|climate| {
        if !climate.as_ref().is_some_and(|(id, seed, _)| *id == world_id && *seed == world.seed) {
            let palette = WorldPalette::new(ctx.db.block_palette().iter().map(|row| (row.variant, row.number)));
            let plan = ClimatePlan::new(content(), world_type, world.seed, &palette).ok()?;
            *climate = Some((world_id, world.seed, plan));
        }
        let (_, _, plan) = climate.as_ref()?;
        world_type.biomes.get(plan.at(f64::from(x) + 0.5, f64::from(z) + 0.5).biome).cloned()
    })
}
