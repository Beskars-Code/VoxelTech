//! Small generation receipts. Discovering terrain must not transfer its block arrays.

use spacetimedb::{ReducerContext, Table};

use super::{new_map::check_generated_for, section::section, world};
use crate::server_owner::require_owner;

#[spacetimedb::table(
    accessor = generated_column,
    public,
    index(accessor = by_position, btree(columns = [world_id, chunk_x, chunk_z]))
)]
pub struct GeneratedColumn {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    pub world_id: u32,
    pub chunk_x: i32,
    pub chunk_z: i32,
}

pub(super) fn reconcile(ctx: &ReducerContext, world_id: u32, chunk_x: i32, chunk_z: i32) {
    let key = (world_id, chunk_x, chunk_z);
    let exists = ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, 0u8)).next().is_some();
    let marker = ctx.db.generated_column().by_position().filter(key).next();
    match (exists, marker) {
        (true, None) => { ctx.db.generated_column().insert(GeneratedColumn { id: 0, world_id, chunk_x, chunk_z }); }
        (false, Some(row)) => { ctx.db.generated_column().id().delete(row.id); }
        _ => {}
    }
}

pub(super) fn remove_all(ctx: &ReducerContext, world_id: u32) {
    ctx.db.generated_column().by_position().delete(world_id);
}

pub(super) fn remove_column(ctx: &ReducerContext, world_id: u32, chunk_x: i32, chunk_z: i32) {
    ctx.db.generated_column().by_position().delete((world_id, chunk_x, chunk_z));
}

pub(super) fn rebuild_after_clear(ctx: &ReducerContext, world_id: u32) {
    remove_all(ctx, world_id);
    for row in ctx.db.section().by_position().filter(world_id).filter(|row| row.level == 0) {
        ctx.db.generated_column().insert(GeneratedColumn { id: 0, world_id, chunk_x: row.chunk_x, chunk_z: row.chunk_z });
    }
}

/// Upgrades old saved terrain only where the follower is about to work. Each call
/// checks at most 64 indexed positions and never changes blocks or player edits.
#[spacetimedb::reducer]
pub fn backfill_generated_columns(
    ctx: &ReducerContext,
    world_id: u32,
    seed: u64,
    min_x: i32,
    min_z: i32,
    side: u8,
) -> Result<(), String> {
    require_owner(ctx)?;
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    check_generated_for(ctx, &world, seed)?;
    if !(1..=8).contains(&side) { return Err("backfill side must be between 1 and 8 columns".into()); }
    let max_x = min_x.checked_add(i32::from(side)).ok_or("backfill x is outside the coordinate range")?;
    let max_z = min_z.checked_add(i32::from(side)).ok_or("backfill z is outside the coordinate range")?;
    for z in min_z..max_z {
        for x in min_x..max_x {
            reconcile(ctx, world_id, x, z);
        }
    }
    Ok(())
}
