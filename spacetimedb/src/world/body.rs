//! Bodies against the blocks: where a player's hitbox fits, which players a block would be inside, and where
//! something falling comes to rest.

use spacetimedb::ReducerContext;

use super::edit::{is_solid, is_solid_number};
use super::section::{highest_below, is_generated};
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

/// The height something falling straight down from `at` (blocks) comes to rest at: the top of the first solid block
/// below it, or `at`'s own height where its column is not stored.
pub fn resting_height(ctx: &ReducerContext, world_id: u32, [x, y, z]: [f64; 3]) -> f64 {
    let [column_x, column_z] = [x, z].map(|value| value.floor() as i64);
    if !is_generated(ctx, world_id, [column_x, 0, column_z]) {
        return y;
    }
    let top = highest_below(ctx, world_id, [column_x, y.floor() as i64, column_z], |number| is_solid_number(ctx, number));
    top.map_or(0.0, |level| (level + 1) as f64)
}

/// The middle of the cell at `at`, in blocks: where what a block gives or held falls from.
pub fn center_of([x, y, z]: [i64; 3]) -> [f64; 3] {
    [x as f64 + 0.5, y as f64 + 0.5, z as f64 + 0.5]
}

/// The height of the feet of a player standing on the highest solid block of the column
/// (x, z), in a world `height` blocks tall; 0 where none is stored.
pub(super) fn standing_height(ctx: &ReducerContext, world_id: u32, [x, z]: [i64; 2], height: u32) -> f64 {
    let top = highest_below(ctx, world_id, [x, i64::from(height) - 1, z], |number| is_solid_number(ctx, number));
    top.map_or(0.0, |y| (y + 1) as f64)
}
