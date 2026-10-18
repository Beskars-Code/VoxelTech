//! Players getting hurt (creatures bite them), and coming back when their
//! health runs out: at their world's spawn, every stat full, keeping what they
//! carry (nothing drops yet).

use spacetimedb::{Identity, ReducerContext};

use super::location::{location_of, move_player};
use super::name_of;
use super::stats::{HEALTH, player_stat, refill_stats};
use crate::world::spawn_feet;

/// Takes `damage` from a player's health; at 0 they come back at their world's spawn. Returns whether they died.
pub fn hurt_player(ctx: &ReducerContext, identity: Identity, damage: f32) -> bool {
    let Some(row) = ctx.db.player_stat().owner().filter(identity).find(|row| row.stat == HEALTH) else { return false };
    let value = row.value - damage.max(0.0);
    if value > 0.0 {
        ctx.db.player_stat().id().update(super::stats::PlayerStat { value, ..row });
        return false;
    }
    log::info!("{} died", name_of(ctx, identity));
    refill_stats(ctx, identity);
    if let Some(location) = location_of(ctx, identity)
        && let Some(feet) = spawn_feet(ctx, location.world_id)
        && let Err(message) = move_player(ctx, identity, location.world_id, feet)
    {
        log::warn!("could not bring {identity} back to spawn: {message}");
    }
    true
}
