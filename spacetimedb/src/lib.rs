//! The VoxelTech server module: the authority over every world. Clients call
//! reducers, and reducers check `ctx.sender()` before changing anything.

mod block_palette;
mod bookmarks;
mod chat;
mod crafting;
mod creatures;
mod definitions;
mod items;
mod machines;
mod players;
mod server_owner;
mod sky;
mod weather;
mod world;
mod world_items;

use spacetimedb::ReducerContext;

/// Runs once, when the database is first published (or wiped).
#[spacetimedb::reducer(init)]
pub fn init(ctx: &ReducerContext) -> Result<(), String> {
    server_owner::record_owner(ctx);
    log::info!("server owner is {}", ctx.sender());
    sync_with_definitions(ctx)
}

/// Brings the database up to date with the definitions in this module
/// version. `init` does not run again on a republish, so the world generator
/// calls this when it starts. Safe to call any number of times.
#[spacetimedb::reducer]
pub fn sync_content(ctx: &ReducerContext) -> Result<(), String> {
    server_owner::require_owner(ctx)?;
    sync_with_definitions(ctx)
}

fn sync_with_definitions(ctx: &ReducerContext) -> Result<(), String> {
    definitions::publish_definition_files(ctx);
    block_palette::sync_block_palette(ctx)?;
    world::create_home_world(ctx);
    creatures::sync_creatures(ctx);
    world::start_packing(ctx);
    Ok(())
}
