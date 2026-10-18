//! Items nobody picks up go after a while. A timer runs every few seconds while any item lies in the world, and
//! timer rows survive a server restart.

use std::time::Duration;

use spacetimedb::{ReducerContext, ScheduleAt, Table, TimeDuration};

use super::world_item;

/// How long an item lies in the world before it goes.
const LIFETIME: Duration = Duration::from_secs(5 * 60);
/// How often old items are removed.
const EVERY: Duration = Duration::from_secs(10);

/// The next removal of old items. Only the server reads it.
#[spacetimedb::table(accessor = despawn_timer, scheduled(despawn_items))]
pub struct DespawnTimer {
    #[primary_key]
    #[auto_inc]
    scheduled_id: u64,
    scheduled_at: ScheduleAt,
}

/// Schedules the next removal unless one is already scheduled.
pub(super) fn keep_running(ctx: &ReducerContext) {
    if ctx.db.despawn_timer().count() == 0 {
        schedule(ctx);
    }
}

fn schedule(ctx: &ReducerContext) {
    ctx.db.despawn_timer().insert(DespawnTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Time(ctx.timestamp + TimeDuration::from(EVERY)) });
}

/// Removes the items that have lain in the world for LIFETIME, then schedules the next removal while any are left.
/// Only the server's scheduler calls it.
#[spacetimedb::reducer]
pub fn despawn_items(ctx: &ReducerContext, _timer: DespawnTimer) -> Result<(), String> {
    if ctx.sender() != ctx.database_identity() {
        return Err("only the server removes old items".to_string());
    }
    let lifetime = TimeDuration::from(LIFETIME);
    let old: Vec<u64> = ctx.db.world_item().iter().filter(|item| item.dropped_at + lifetime <= ctx.timestamp).map(|item| item.id).collect();
    for id in old {
        ctx.db.world_item().id().delete(id);
    }
    if ctx.db.world_item().count() > 0 {
        schedule(ctx);
    }
    Ok(())
}
