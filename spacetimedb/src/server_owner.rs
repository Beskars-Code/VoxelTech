//! The identity that first published this database. Server tooling (the
//! world generator) connects with it. Not to be confused with player operators.

use spacetimedb::{Identity, ReducerContext, Table};

#[spacetimedb::table(accessor = server_owner)]
pub struct ServerOwner {
    #[primary_key]
    pub id: u8,
    pub identity: Identity,
}

const ONLY_ROW: u8 = 0;

/// Called from `init`, where the sender is the publisher.
pub fn record_owner(ctx: &ReducerContext) {
    ctx.db.server_owner().insert(ServerOwner { id: ONLY_ROW, identity: ctx.sender() });
}

pub fn require_owner(ctx: &ReducerContext) -> Result<(), String> {
    if is_owner(ctx, ctx.sender()) { Ok(()) } else { Err("only the server owner can do this".to_string()) }
}

pub fn is_owner(ctx: &ReducerContext, identity: Identity) -> bool {
    ctx.db.server_owner().id().find(ONLY_ROW).is_some_and(|owner| owner.identity == identity)
}
