//! Players: who has connected, their names, who is an operator, their game
//! mode and abilities, where they are, and their stats (health, energy).

mod abilities;
mod location;
mod names;
mod operators;
mod speed;
mod stats;

use spacetimedb::{ConnectionId, Identity, ReducerContext, Table};

pub use abilities::{GameMode, PlayerAbilities, abilities_of, save_abilities};
pub use location::{PlayerLocation, hold_player, location_of, locations_in, move_player};
pub use names::{find_player, name_of};
pub use operators::{grant_operator, is_operator, revoke_operator};

use crate::items::give_starting_containers;

#[spacetimedb::table(accessor = player, public)]
pub struct Player {
    #[primary_key]
    pub identity: Identity,
    pub online: bool,
}

/// Each open connection: every game on one computer logs in as the same player,
/// who stays online while any of them is open. Only the server reads it.
#[spacetimedb::table(accessor = player_connection)]
pub struct PlayerConnection {
    #[primary_key]
    pub id: ConnectionId,
    #[index(btree)]
    pub identity: Identity,
}

#[spacetimedb::reducer(client_connected)]
pub fn client_connected(ctx: &ReducerContext) {
    let identity = ctx.sender();
    if let Some(id) = ctx.connection_id() {
        ctx.db.player_connection().insert(PlayerConnection { id, identity });
    }
    match ctx.db.player().identity().find(identity) {
        Some(player) => {
            ctx.db.player().identity().update(Player { online: true, ..player });
        }
        None => {
            ctx.db.player().insert(Player { identity, online: true });
            operators::make_first_player_operator(ctx, identity);
        }
    }
    // A returning player's first report must be where they left, however long ago that was.
    speed::forget_last_report(ctx, identity);
    names::give_name(ctx, identity);
    abilities::give_abilities(ctx, identity);
    stats::give_stats(ctx, identity);
    give_starting_containers(ctx, identity);
    log::info!("{} ({identity}) connected", name_of(ctx, identity));
}

#[spacetimedb::reducer(client_disconnected)]
pub fn client_disconnected(ctx: &ReducerContext) {
    let identity = ctx.sender();
    log::info!("{identity} disconnected");
    if let Some(id) = ctx.connection_id() {
        ctx.db.player_connection().id().delete(id);
    }
    if ctx.db.player_connection().identity().filter(identity).next().is_some() {
        return;
    }
    if let Some(player) = ctx.db.player().identity().find(identity) {
        ctx.db.player().identity().update(Player { online: false, ..player });
    }
}

/// Online players, for checks that involve everyone present (a block placed inside someone).
pub fn online_players(ctx: &ReducerContext) -> Vec<Identity> {
    ctx.db.player().iter().filter(|player| player.online).map(|player| player.identity).collect()
}
