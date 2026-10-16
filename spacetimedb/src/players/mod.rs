//! Players: who has connected, their names, who is an operator, their game
//! mode and abilities, where they are, and their stats (health, energy).

mod abilities;
mod location;
mod names;
mod operators;
mod speed;
mod stats;

use spacetimedb::{Identity, ReducerContext, Table};

pub use abilities::{GameMode, PlayerAbilities, abilities_of, save_abilities};
pub use location::{PlayerLocation, location_of, move_player};
pub use names::{find_player, name_of};
pub use operators::{grant_operator, is_operator, revoke_operator};

use crate::items::give_starting_containers;

#[spacetimedb::table(accessor = player, public)]
pub struct Player {
    #[primary_key]
    pub identity: Identity,
    pub online: bool,
}

#[spacetimedb::reducer(client_connected)]
pub fn client_connected(ctx: &ReducerContext) {
    let identity = ctx.sender();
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
    if let Some(player) = ctx.db.player().identity().find(ctx.sender()) {
        ctx.db.player().identity().update(Player { online: false, ..player });
    }
    log::info!("{} disconnected", ctx.sender());
}

/// Online players, for checks that involve everyone present (a block placed inside someone).
pub fn online_players(ctx: &ReducerContext) -> Vec<Identity> {
    ctx.db.player().iter().filter(|player| player.online).map(|player| player.identity).collect()
}
