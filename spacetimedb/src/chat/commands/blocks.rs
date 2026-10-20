//! `/setblock`, like Minecraft's: sets one block, for building test scenes.

use content::Facing;
use spacetimedb::ReducerContext;

use super::{Command, Outcome, coordinate, usage};
use crate::players::location_of;
use crate::world::put_block;

pub const SETBLOCK: Command = Command {
    name: "setblock",
    usage: "<x y z> <block|air> [up|down|north|east|south|west]",
    about: "sets the block at x y z (in blocks; ~ counts from where you stand) to a block such as voxeltech:torch (torch for short), \
            or to air, facing up or the side given (a torch on a wall faces away from it)",
    for_operators: true,
    run: setblock,
};

fn setblock(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let (coordinates, block, facing) = split(arguments)?;
    let from = location_of(ctx, ctx.sender()).ok_or("the server does not know where you are yet")?;
    let base = [from.x, from.y, from.z];
    let mut at = [0; 3];
    for (axis, word) in coordinates.into_iter().enumerate() {
        let value = coordinate(word, base[axis], false).ok_or_else(|| format!("{word} is not a number or ~"))?;
        at[axis] = value.floor() as i64;
    }
    let variant = variant_named(block);
    put_block(ctx, from.world_id, at, variant.as_deref(), facing)?;
    // Air keeps no facing, so the reply names none.
    let facing_words = if variant.is_some() { format!(" facing {}", facing.name()) } else { String::new() };
    Ok(format!("Set {} {} {} to {block}{facing_words}", at[0], at[1], at[2]))
}

/// The coordinates, the block and the facing (up unless a side is given) of a `/setblock` line.
fn split<'a>(arguments: &[&'a str]) -> Result<([&'a str; 3], &'a str, Facing), String> {
    match *arguments {
        [x, y, z, block] => Ok(([x, y, z], block, Facing::Up)),
        [x, y, z, block, side] => {
            let facing = Facing::ALL.into_iter().find(|facing| facing.name() == side).ok_or_else(|| format!("{side} is not up, down, north, east, south or west"))?;
            Ok(([x, y, z], block, facing))
        }
        _ => Err(usage(SETBLOCK.name, SETBLOCK.usage)),
    }
}

/// The variant a block word names (`torch` is short for `voxeltech:torch`), or `None` for air.
fn variant_named(block: &str) -> Option<String> {
    match block {
        "air" => None,
        named if named.contains(':') => Some(named.to_string()),
        short => Some(format!("voxeltech:{short}")),
    }
}
