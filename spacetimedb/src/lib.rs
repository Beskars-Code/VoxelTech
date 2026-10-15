use spacetimedb::{Identity, ReducerContext, Table};

/// One row per client identity that has ever connected.
#[spacetimedb::table(accessor = player, public)]
pub struct Player {
    #[primary_key]
    pub identity: Identity,
    pub online: bool,
}

#[spacetimedb::reducer(client_connected)]
pub fn client_connected(ctx: &ReducerContext) {
    match ctx.db.player().identity().find(ctx.sender()) {
        Some(player) => {
            ctx.db.player().identity().update(Player { online: true, ..player });
        }
        None => {
            ctx.db.player().insert(Player { identity: ctx.sender(), online: true });
        }
    }
    log::info!("{} connected", ctx.sender());
}

#[spacetimedb::reducer(client_disconnected)]
pub fn client_disconnected(ctx: &ReducerContext) {
    if let Some(player) = ctx.db.player().identity().find(ctx.sender()) {
        ctx.db.player().identity().update(Player { online: false, ..player });
    }
    log::info!("{} disconnected", ctx.sender());
}
