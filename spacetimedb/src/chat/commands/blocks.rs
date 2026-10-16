//! `/setblock`, like Minecraft's: sets one block, for building test scenes.

use spacetimedb::ReducerContext;

use super::{Command, Outcome, coordinate, usage};
use crate::players::location_of;
use crate::world::put_block;

pub const SETBLOCK: Command = Command {
    name: "setblock",
    usage: "<x y z> <block|air>",
    about: "sets the block at x y z (in blocks; ~ counts from where you stand) to a block such as voxeltech:torch (torch for short), or to air",
    for_operators: true,
    run: setblock,
};

fn setblock(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let [x, y, z, block] = arguments else {
        return Err(usage(SETBLOCK.name, SETBLOCK.usage));
    };
    let from = location_of(ctx, ctx.sender()).ok_or("the server does not know where you are yet")?;
    let base = [from.x, from.y, from.z];
    let mut at = [0; 3];
    for (axis, word) in [x, y, z].into_iter().enumerate() {
        let value = coordinate(word, base[axis], false).ok_or_else(|| format!("{word} is not a number or ~"))?;
        at[axis] = value.floor() as i64;
    }
    let variant = match *block {
        "air" => None,
        named if named.contains(':') => Some(named.to_string()),
        short => Some(format!("voxeltech:{short}")),
    };
    put_block(ctx, from.world_id, at, variant.as_deref())?;
    Ok(format!("Set {} {} {} to {block}", at[0], at[1], at[2]))
}
