//! Worlds and the sections of blocks they are made of.

mod body;
mod breaking;
mod columns;
mod edit;
mod facing;
mod fluids;
mod footprint;
mod hanging;
mod new_map;
mod orientation;
mod section;

pub use body::{body_fits, center_of, resting_height};
pub use edit::{check_reach, is_solid, put_block, standing_cell};
pub use new_map::{is_getting_new_map, replace_map};
pub use section::{locate, section_blocks, start_packing};

use content::WorldType;
use spacetimedb::{ReducerContext, Table};

use crate::definitions::content;
use crate::server_owner::require_owner;

/// One playable place, made from a world type and a seed.
#[spacetimedb::table(accessor = world, public)]
pub struct World {
    #[primary_key]
    #[auto_inc]
    pub id: u32,
    /// The world type's ID, such as `voxeltech:terra`.
    pub world_type: String,
    pub seed: u64,
}

/// Where players start in a world: dry, gentle ground near the center, chosen
/// by the world generator (it knows the terrain; the server does not).
#[spacetimedb::table(accessor = world_spawn, public)]
pub struct WorldSpawn {
    #[primary_key]
    pub world_id: u32,
    pub x: i64,
    pub z: i64,
}

/// Records a world's spawn, found in the map `seed` grows. Only the server owner (the world
/// generator) may set it. After the map was replaced, it also brings the world's players there.
#[spacetimedb::reducer]
pub fn set_spawn(ctx: &ReducerContext, world_id: u32, seed: u64, x: i64, z: i64) -> Result<(), String> {
    require_owner(ctx)?;
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    new_map::check_generated_for(ctx, &world, seed)?;
    let world_type = content()
        .world_type(&world.world_type)
        .ok_or_else(|| format!("world {world_id} has unknown type '{}'", world.world_type))?;
    let half = i64::from(world_type.size / 2);
    if !(-half..half).contains(&x) || !(-half..half).contains(&z) {
        return Err(format!("spawn ({x}, {z}) is outside {}", world_type.id));
    }
    let spawn = WorldSpawn { world_id, x, z };
    if ctx.db.world_spawn().world_id().find(world_id).is_some() {
        ctx.db.world_spawn().world_id().update(spawn);
    } else {
        ctx.db.world_spawn().insert(spawn);
    }
    new_map::finish(ctx, world_id, world_type.height, (x, z))
}

/// Gives a world the seed it had before the database was wiped, so the world generator rebuilds the
/// same land (and every spot written down stays where it was). Only the server owner, and only
/// while none of the world's land is stored: stored land would not match the new seed.
#[spacetimedb::reducer]
pub fn set_world_seed(ctx: &ReducerContext, world_id: u32, seed: u64) -> Result<(), String> {
    require_owner(ctx)?;
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    if section::has_land(ctx, world_id) {
        return Err(format!("world {world_id} already has land stored: its seed stays {}", world.seed));
    }
    log::info!("world {world_id} now has seed {seed} (was {})", world.seed);
    ctx.db.world().id().update(World { seed, ..world });
    Ok(())
}

/// The block column (x, z) new players arrive at in a world, once the world generator recorded it.
/// Where a player standing at the world's spawn has their feet; None before the world has a spawn.
pub fn spawn_feet(ctx: &ReducerContext, world_id: u32) -> Option<[f64; 3]> {
    let (x, z) = spawn_of(ctx, world_id)?;
    let height = world_type_of(ctx, world_id).ok()?.height;
    Some([x as f64 + 0.5, body::standing_height(ctx, world_id, [x, z], height), z as f64 + 0.5])
}

pub fn spawn_of(ctx: &ReducerContext, world_id: u32) -> Option<(i64, i64)> {
    ctx.db.world_spawn().world_id().find(world_id).map(|spawn| (spawn.x, spawn.z))
}

/// The type of a stored world, such as Terra.
pub fn world_type_of(ctx: &ReducerContext, world_id: u32) -> Result<&'static WorldType, String> {
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    content().world_type(&world.world_type).ok_or_else(|| format!("world {world_id} has unknown type '{}'", world.world_type))
}

/// Creates the home world (Terra) once, with a random seed.
pub fn create_home_world(ctx: &ReducerContext) {
    let home = content().home_world_type().id.as_str();
    if ctx.db.world().iter().any(|world| world.world_type == home) {
        return;
    }
    let world = ctx.db.world().insert(World { id: 0, world_type: home.to_string(), seed: ctx.random() });
    log::info!("created world {} ({home}) with seed {}", world.id, world.seed);
}
