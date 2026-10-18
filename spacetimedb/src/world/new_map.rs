//! Replacing a world's map (`/newworld`): its old sections go in small batches, then the world
//! generator builds the new map, and recording its spawn brings the world's players there.

use spacetimedb::{ReducerContext, ScheduleAt, Table};

use super::body::standing_height;
use super::section::{remove_batch, remove_column};
use super::{World, world, world_spawn};
use crate::definitions::content;
use crate::players::{hold_player, locations_in, move_player};
use crate::world_items;

/// Old sections removed per transaction: about 3.4 MB, so no commit and no update to the games is huge.
const CLEARING_BATCH: usize = 500;

/// A world whose map is being replaced. While `clearing`, its old sections are being removed and
/// nothing may be stored; then the world generator builds the new map, and `set_spawn` ends it.
#[spacetimedb::table(accessor = new_map, public)]
pub struct NewMap {
    #[primary_key]
    pub world_id: u32,
    #[default(false)]
    pub clearing: bool,
}

/// The next batch of a world's old sections to remove. Only the server reads it.
#[spacetimedb::table(accessor = clearing_timer, scheduled(clear_old_map))]
pub struct ClearingTimer {
    #[primary_key]
    #[auto_inc]
    scheduled_id: u64,
    scheduled_at: ScheduleAt,
    world_id: u32,
}

/// Replaces the home world's map with the one `seed` grows (the world generator makes no other
/// world yet). The spawn and the items lying there go at once and the old sections in batches, players' edits too. Each
/// player is held where they are, over a hole, so their game keeps them still until the new spawn.
pub fn replace_map(ctx: &ReducerContext, world_id: u32, seed: u64) -> Result<(), String> {
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    let home = content().home_world_type();
    if world.world_type != home.id.as_str() {
        return Err(format!("only {} can get a new map: the world generator makes no other world yet", home.name));
    }
    ctx.db.world_spawn().world_id().delete(world_id);
    world_items::remove_all_in(ctx, world_id);
    crate::creatures::clear_creatures(ctx, world_id);
    start_clearing(ctx, world_id);
    for location in locations_in(ctx, world_id) {
        remove_column(ctx, world_id, [location.x, location.z]);
        hold_player(ctx, &location);
    }
    log::info!("world {world_id} gets a new map with seed {seed} (was {})", world.seed);
    ctx.db.world().id().update(World { seed, ..world });
    Ok(())
}

/// Marks the world clearing and schedules its first batch, unless a clearing is already under way.
fn start_clearing(ctx: &ReducerContext, world_id: u32) {
    if ctx.db.new_map().world_id().find(world_id).is_some_and(|row| row.clearing) {
        return;
    }
    ctx.db.new_map().world_id().delete(world_id);
    ctx.db.new_map().insert(NewMap { world_id, clearing: true });
    schedule_batch(ctx, world_id);
}

fn schedule_batch(ctx: &ReducerContext, world_id: u32) {
    ctx.db.clearing_timer().insert(ClearingTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Time(ctx.timestamp), world_id });
}

/// Removes the next batch of a world's old sections and schedules the one after; once none are
/// left, the world generator may store the new map. Only the server's scheduler calls it.
#[spacetimedb::reducer]
pub fn clear_old_map(ctx: &ReducerContext, timer: ClearingTimer) -> Result<(), String> {
    if ctx.sender() != ctx.database_identity() {
        return Err("only the server clears old maps".to_string());
    }
    if remove_batch(ctx, timer.world_id, CLEARING_BATCH) == CLEARING_BATCH {
        schedule_batch(ctx, timer.world_id);
        return Ok(());
    }
    log::info!("world {} has removed its old map", timer.world_id);
    if let Some(row) = ctx.db.new_map().world_id().find(timer.world_id) {
        ctx.db.new_map().world_id().update(NewMap { clearing: false, ..row });
    }
    Ok(())
}

/// Whether a world's map is being replaced: from `/newworld` until the new spawn is recorded.
pub fn is_getting_new_map(ctx: &ReducerContext, world_id: u32) -> bool {
    ctx.db.new_map().world_id().find(world_id).is_some()
}

/// Refuses land or a spawn the world generator made for another seed (the map was replaced
/// meanwhile), and any at all while the old map is still being removed.
pub(super) fn check_generated_for(ctx: &ReducerContext, world: &World, seed: u64) -> Result<(), String> {
    if seed != world.seed {
        return Err(format!("made for seed {seed}, but world {} now has seed {} (its map was replaced)", world.id, world.seed));
    }
    if ctx.db.new_map().world_id().find(world.id).is_some_and(|row| row.clearing) {
        return Err(format!("world {} is still removing its old map", world.id));
    }
    Ok(())
}

/// Once a replaced map's spawn is recorded, brings every player in the world, online or not, onto
/// the ground there (the world generator stores it before the spawn) and ends the replacement.
pub(super) fn finish(ctx: &ReducerContext, world_id: u32, height: u32, (x, z): (i64, i64)) -> Result<(), String> {
    if !ctx.db.new_map().world_id().delete(world_id) {
        return Ok(());
    }
    let feet = [x as f64 + 0.5, standing_height(ctx, world_id, [x, z], height), z as f64 + 0.5];
    let locations = locations_in(ctx, world_id);
    log::info!("moving {} players to the new spawn of world {world_id}", locations.len());
    for location in locations {
        move_player(ctx, location.identity, world_id, feet)?;
    }
    Ok(())
}
