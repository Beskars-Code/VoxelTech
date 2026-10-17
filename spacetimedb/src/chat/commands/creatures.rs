//! `/creatures`: how many creatures your world holds, or `clear` to remove them all.

use spacetimedb::ReducerContext;

use super::{Command, Outcome, usage};
use crate::creatures::{clear_creatures, count_creatures};
use crate::players::location_of;

pub const CREATURES: Command = Command {
    name: "creatures",
    usage: "[clear]",
    about: "tells how many creatures your world holds; clear removes them all",
    for_operators: true,
    run: creatures,
};

fn creatures(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let world_id = location_of(ctx, ctx.sender()).ok_or("the server does not know where you are yet")?.world_id;
    match *arguments {
        [] => Ok(format!("This world holds {} creatures", count_creatures(ctx, world_id))),
        ["clear"] => Ok(format!("Removed {} creatures", clear_creatures(ctx, world_id))),
        _ => Err(usage(CREATURES.name, CREATURES.usage)),
    }
}
