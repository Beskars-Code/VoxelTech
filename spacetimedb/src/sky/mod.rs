//! What the server knows about day and night: how far operators moved each world's clock
//! forward with `/time`. The time of day and the moons are a pure function of the world's sky
//! section, the UTC time and this offset (`crates/sky`), so every game computes them; the
//! server computes them too when a player asks the time.

use content::WorldSky;
use spacetimedb::{ReducerContext, Table, Timestamp};

use crate::world::world_type_of;

/// Seconds an operator moved a world's clock forward. It only ever grows, so moon phases keep their order.
#[spacetimedb::table(accessor = world_clock, public)]
pub struct WorldClock {
    #[primary_key]
    pub world_id: u32,
    pub offset: f64,
}

/// Seconds since the Unix epoch, as the games count them.
pub fn utc(timestamp: Timestamp) -> f64 {
    timestamp.to_micros_since_unix_epoch() as f64 / 1_000_000.0
}

/// The world type's day and night, or why it has none.
pub fn sky_of(ctx: &ReducerContext, world_id: u32) -> Result<&'static WorldSky, String> {
    let world_type = world_type_of(ctx, world_id)?;
    world_type.sky.as_ref().ok_or_else(|| format!("{} has no day and night", world_type.name))
}

pub fn clock_offset(ctx: &ReducerContext, world_id: u32) -> f64 {
    ctx.db.world_clock().world_id().find(world_id).map_or(0.0, |clock| clock.offset)
}

/// Moves a world's clock forward by some seconds (never back).
pub fn advance_clock(ctx: &ReducerContext, world_id: u32, seconds: f64) {
    let row = WorldClock { world_id, offset: clock_offset(ctx, world_id) + seconds.max(0.0) };
    if ctx.db.world_clock().world_id().find(world_id).is_some() {
        ctx.db.world_clock().world_id().update(row);
    } else {
        ctx.db.world_clock().insert(row);
    }
}
