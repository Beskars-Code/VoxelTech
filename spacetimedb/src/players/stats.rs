//! A player's stats (health, energy, hydration): one value per stat in the
//! player creature's definition (`stats` in `definitions/entities/`), held by
//! the server. Each player reads only their own through the `my_stat` view;
//! no reducer lets a client change one.

use spacetimedb::{Identity, ReducerContext, Table, ViewContext};

use crate::definitions::content;

/// The stat creatures take when they bite, such as the player's health.
pub const HEALTH: &str = "health";

/// Private: each player reads only their own through `my_stat`.
#[spacetimedb::table(accessor = player_stat)]
pub struct PlayerStat {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub owner: Identity,
    /// The stat's ID in the player creature's definition, such as `health`.
    pub stat: String,
    /// From 0 to the stat's `max`.
    pub value: f32,
}

/// The stats of whoever is asking.
#[spacetimedb::view(accessor = my_stat, public)]
fn my_stat(ctx: &ViewContext) -> Vec<PlayerStat> {
    ctx.db.player_stat().owner().filter(ctx.sender()).collect()
}

/// Fills every stat of a player to its `max` (coming back after dying).
pub fn refill_stats(ctx: &ReducerContext, player: Identity) {
    give_stats(ctx, player);
    for stat in &content().player_entity().stats {
        if let Some(row) = ctx.db.player_stat().owner().filter(player).find(|row| row.stat == stat.id) {
            ctx.db.player_stat().id().update(PlayerStat { value: stat.max, ..row });
        }
    }
}

/// Gives a player a full row for each stat they lack (a new player, or a stat
/// added since), and lowers a row above its stat's `max` to it (a `max`
/// lowered since). A row whose stat was removed stays, ignored. Safe to call
/// on every connect.
pub fn give_stats(ctx: &ReducerContext, player: Identity) {
    let rows: Vec<PlayerStat> = ctx.db.player_stat().owner().filter(player).collect();
    for stat in &content().player_entity().stats {
        match rows.iter().find(|row| row.stat == stat.id) {
            None => {
                ctx.db.player_stat().insert(PlayerStat { id: 0, owner: player, stat: stat.id.clone(), value: stat.max });
            }
            Some(row) if row.value > stat.max => {
                ctx.db.player_stat().id().update(PlayerStat { id: row.id, owner: player, stat: stat.id.clone(), value: stat.max });
            }
            Some(_) => {}
        }
    }
}
