//! The name each player is shown as and called by in commands.

use spacetimedb::{Identity, ReducerContext, Table};

#[spacetimedb::table(accessor = player_name, public)]
pub struct PlayerName {
    #[primary_key]
    pub identity: Identity,
    #[unique]
    pub name: String,
}

/// Gives a new player a name from the end of their identity, such as
/// `Player3cec51`, unless they have one.
pub fn give_name(ctx: &ReducerContext, identity: Identity) {
    if ctx.db.player_name().identity().find(identity).is_some() {
        return;
    }
    let hex = identity.to_string();
    let base = format!("Player{}", &hex[hex.len().saturating_sub(6)..]);
    let mut name = base.clone();
    let mut extra = 2;
    while ctx.db.player_name().name().find(&name).is_some() {
        name = format!("{base}_{extra}");
        extra += 1;
    }
    ctx.db.player_name().insert(PlayerName { identity, name });
}

pub fn name_of(ctx: &ReducerContext, identity: Identity) -> String {
    ctx.db.player_name().identity().find(identity).map_or_else(|| identity.to_string(), |row| row.name)
}

/// The player with this name, ignoring case.
pub fn find_player(ctx: &ReducerContext, name: &str) -> Option<Identity> {
    ctx.db.player_name().iter().find(|row| row.name.eq_ignore_ascii_case(name)).map(|row| row.identity)
}
