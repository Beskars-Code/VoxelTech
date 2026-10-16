//! `/tp`, like Minecraft's: moves a player to another player or to a place.
//! Land not generated yet is fine: the world generator follows players, and
//! the game holds them in place until the ground under them arrives.

use spacetimedb::ReducerContext;

use super::{Command, Outcome, coordinate, player_called, usage, who};
use crate::players::{PlayerLocation, location_of, move_player};
use crate::world::body_fits;

pub const TP: Command = Command {
    name: "tp",
    usage: "[player] <player|x y z>",
    about: "moves you (or a player) to a player, or to x y z in blocks; ~ counts from where they are, and me is you",
    for_operators: true,
    run: tp,
};

/// Where a move ends: the world, the feet, and how the reply names it.
struct Destination {
    world_id: u32,
    feet: [f64; 3],
    name: String,
}

fn tp(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let (mover, rest) = match arguments.len() {
        1 | 3 => (ctx.sender(), arguments),
        2 | 4 => (player_called(ctx, arguments[0])?, &arguments[1..]),
        _ => return Err(usage(TP.name, TP.usage)),
    };
    let from = location_of(ctx, mover).ok_or_else(|| format!("the server does not know where {} is yet", who(ctx, mover)))?;
    let destination = destination(ctx, rest, &from)?;
    if destination.world_id != from.world_id {
        return Err(format!("{} is in another world", destination.name));
    }
    if !body_fits(ctx, destination.world_id, destination.feet) {
        return Err(format!("{} is inside blocks", destination.name));
    }
    move_player(ctx, mover, destination.world_id, destination.feet)?;
    Ok(format!("Moved {} to {}", who(ctx, mover), destination.name))
}

/// A player's location (one word), or x y z counted from `from` with `~`.
fn destination(ctx: &ReducerContext, words: &[&str], from: &PlayerLocation) -> Result<Destination, String> {
    if let [name] = words {
        let player = player_called(ctx, name)?;
        let to = location_of(ctx, player).ok_or_else(|| format!("the server does not know where {} is yet", who(ctx, player)))?;
        return Ok(Destination { world_id: to.world_id, feet: [to.x, to.y, to.z], name: who(ctx, player) });
    }
    let base = [from.x, from.y, from.z];
    let mut feet = [0.0; 3];
    for (axis, word) in words.iter().enumerate() {
        feet[axis] = coordinate(word, base[axis], axis != 1).ok_or_else(|| format!("{word} is not a number or ~"))?;
    }
    let name = format!("{:.1} {:.1} {:.1}", feet[0], feet[1], feet[2]);
    Ok(Destination { world_id: from.world_id, feet, name })
}
