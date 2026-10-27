//! Dropping items from a player's slots (Minecraft's Q): they land about a block and a half in front of the player's
//! eyes, from where the server last saw them, and fall to the ground.

use spacetimedb::ReducerContext;

use super::spawn;
use crate::definitions::content;
use crate::items::take_from_slot;
use crate::players::{PlayerLocation, location_of};
use crate::world::{is_getting_new_map, is_solid};

/// How far in front of the eyes a dropped item lands, in blocks, unless a wall is closer.
const THROW: f64 = 1.5;
/// How far short of a wall a thrown item stops, in blocks, so it does not sink into it.
const WALL_GAP: f64 = 0.25;

/// Drops one item from a slot of one of your containers, or the whole stack. `yaw` is only the direction you face,
/// in degrees: 0 faces east (+x), 90 south (+z), as Unreal's yaw. Where it lands comes from your saved location.
/// Refused while your world's map is being replaced.
#[spacetimedb::reducer]
pub fn drop_item(ctx: &ReducerContext, container: u64, slot: u32, whole_stack: bool, yaw: f32) -> Result<(), String> {
    if !yaw.is_finite() {
        return Err("a direction must be a number".to_string());
    }
    let location = location_of(ctx, ctx.sender()).ok_or("the server does not know where you are yet")?;
    if is_getting_new_map(ctx, location.world_id) {
        return Err("your world is getting a new map: wait until it is ready".to_string());
    }
    let taken = take_from_slot(ctx, container, slot, whole_stack)?;
    spawn(ctx, location.world_id, landing_point(ctx, &location, yaw), &taken.item, taken.count, taken.wear, Some(ctx.sender()));
    Ok(())
}

/// The point THROW blocks in front of a player's eyes along `yaw`, or just short of the first solid block on the way.
fn landing_point(ctx: &ReducerContext, location: &PlayerLocation, yaw: f32) -> [f64; 3] {
    let eyes = [location.x, location.y + f64::from(content().player_entity().body.eye_height), location.z];
    let (sin, cos) = f64::from(yaw).to_radians().sin_cos();
    let along = clear_distance(ctx, location.world_id, eyes, [cos, sin]);
    [eyes[0] + cos * along, eyes[1], eyes[2] + sin * along]
}

/// How far from `from` along the level `direction` (x, z; length 1) the way stays out of solid blocks, up to THROW.
/// It visits every cell the way crosses (a grid walk), so it never slips between two blocks touching at a corner.
fn clear_distance(ctx: &ReducerContext, world_id: u32, from: [f64; 3], direction: [f64; 2]) -> f64 {
    let height = from[1].floor() as i64;
    let start = [from[0], from[2]];
    let mut cell = start.map(|value| value.floor() as i64);
    let step = direction.map(|value| value.signum() as i64);
    let across = direction.map(|value| 1.0 / value.abs());
    let mut next = [0, 1].map(|axis| to_boundary(start[axis], direction[axis]));
    loop {
        let axis = if next[0] <= next[1] { 0 } else { 1 };
        if next[axis] >= THROW {
            return THROW;
        }
        cell[axis] += step[axis];
        if is_solid(ctx, world_id, [cell[0], height, cell[1]]) {
            return (next[axis] - WALL_GAP).max(0.0);
        }
        next[axis] += across[axis];
    }
}

/// How far along `direction` a point at `position` on one axis goes before it enters the next cell on that axis.
fn to_boundary(position: f64, direction: f64) -> f64 {
    if direction > 0.0 {
        (position.floor() + 1.0 - position) / direction
    } else if direction < 0.0 {
        (position - position.floor()) / -direction
    } else {
        f64::INFINITY
    }
}
