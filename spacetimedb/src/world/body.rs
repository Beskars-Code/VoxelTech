//! A player's hitbox against the blocks: where it fits, and which players a block would be inside.

use spacetimedb::ReducerContext;

use super::edit::is_solid;
use crate::definitions::content;

/// A player's hitbox with its feet at `feet`: its low and high corners, in blocks.
pub(super) fn hitbox(feet: [f64; 3]) -> ([f64; 3], [f64; 3]) {
    let body = content().player_entity().body;
    let half = f64::from(body.width) / 2.0;
    ([feet[0] - half, feet[1], feet[2] - half], [feet[0] + half, feet[1] + f64::from(body.height), feet[2] + half])
}

/// Whether a player's hitbox, feet at `feet`, overlaps no solid block. Land
/// not generated yet holds no blocks, so a player always fits there.
pub fn body_fits(ctx: &ReducerContext, world_id: u32, feet: [f64; 3]) -> bool {
    let (low, high) = hitbox(feet);
    let low = low.map(|value| value.floor() as i64);
    let high = high.map(|value| value.ceil() as i64);
    !(low[0]..high[0])
        .flat_map(|x| (low[1]..high[1]).flat_map(move |y| (low[2]..high[2]).map(move |z| [x, y, z])))
        .any(|at| is_solid(ctx, world_id, at))
}

/// The height of the feet of a player standing on the highest solid block of the column
/// (x, z), in a world `height` blocks tall; 0 where none is stored.
pub(super) fn standing_height(ctx: &ReducerContext, world_id: u32, [x, z]: [i64; 2], height: u32) -> f64 {
    let top = (0..i64::from(height)).rev().find(|&y| is_solid(ctx, world_id, [x, y, z]));
    top.map_or(0.0, |y| (y + 1) as f64)
}
