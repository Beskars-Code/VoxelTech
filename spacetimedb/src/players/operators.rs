//! Operators: players allowed to use cheat commands (game modes, flying,
//! god mode) and to make others operators. The server owner always is one.

use spacetimedb::{Identity, ReducerContext, Table};

use super::player;
use crate::server_owner::is_owner;

#[spacetimedb::table(accessor = operator, public)]
pub struct Operator {
    #[primary_key]
    pub identity: Identity,
}

pub fn is_operator(ctx: &ReducerContext, identity: Identity) -> bool {
    is_owner(ctx, identity) || ctx.db.operator().identity().find(identity).is_some()
}

/// The first player to join a world becomes an operator: in solo, the person
/// playing. Call it for a new player only. Server tooling connecting as the
/// owner does not count, and it happens once: removing every operator later
/// does not hand it to whoever joins next.
pub fn make_first_player_operator(ctx: &ReducerContext, identity: Identity) {
    if is_owner(ctx, identity) {
        return;
    }
    let someone_before = ctx.db.player().iter().any(|row| row.identity != identity && !is_owner(ctx, row.identity));
    if !someone_before {
        ctx.db.operator().insert(Operator { identity });
        log::info!("{identity} is the first player, and an operator");
    }
}

/// Returns false when they already were one.
pub fn grant_operator(ctx: &ReducerContext, identity: Identity) -> bool {
    if ctx.db.operator().identity().find(identity).is_some() {
        return false;
    }
    ctx.db.operator().insert(Operator { identity });
    true
}

/// Returns false when they were not one.
pub fn revoke_operator(ctx: &ReducerContext, identity: Identity) -> bool {
    ctx.db.operator().identity().delete(identity)
}
