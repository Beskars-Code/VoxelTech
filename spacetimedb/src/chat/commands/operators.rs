//! `/op` and `/deop`.

use spacetimedb::ReducerContext;

use super::{Command, Outcome, usage};
use crate::players::{find_player, grant_operator, name_of, revoke_operator};

pub const OP: Command = Command { name: "op", usage: "<player>", about: "makes a player an operator (cheats)", for_operators: true, run: op };

pub const DEOP: Command = Command { name: "deop", usage: "<player>", about: "takes operator (cheats) away from a player", for_operators: true, run: deop };

fn op(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let name = arguments.first().ok_or_else(|| usage(OP.name, OP.usage))?;
    let player = find_player(ctx, name).ok_or_else(|| format!("there is no player called {name}"))?;
    let name = name_of(ctx, player);
    if grant_operator(ctx, player) { Ok(format!("{name} is now an operator")) } else { Err(format!("{name} is already an operator")) }
}

fn deop(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let name = arguments.first().ok_or_else(|| usage(DEOP.name, DEOP.usage))?;
    let player = find_player(ctx, name).ok_or_else(|| format!("there is no player called {name}"))?;
    let name = name_of(ctx, player);
    if revoke_operator(ctx, player) { Ok(format!("{name} is no longer an operator")) } else { Err(format!("{name} is not an operator")) }
}
