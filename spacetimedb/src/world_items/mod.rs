//! Items lying in the world: dropped by a player (`drop_item`), and later a
//! broken block's item, a creature's loot or a chest that spills. Each source
//! makes one call to `spawn`, which lets the item fall onto the ground and
//! joins it to the same item lying there. A player picks up what lies near
//! their feet as they move (`pickup.rs`), and what nobody picks up goes after
//! five minutes (`despawn.rs`).

mod despawn;
mod drop;
mod pickup;

pub use pickup::pick_up_near;

use std::time::Duration;

use spacetimedb::{Identity, ReducerContext, Table, TimeDuration, Timestamp};

use crate::definitions::content;
use crate::world::resting_height;

/// How long the player who threw an item waits before they can pick it back up; everyone else may at once.
const THROWER_WAIT: Duration = Duration::from_secs(2);
/// The side of the square cells items are found by, in blocks: wider than any reach around a point.
const CELL: f64 = 4.0;
/// How close a new item must land to the same item for the two to make one pile, in blocks.
const MERGE: f64 = 1.0;

/// Some items of one type lying on the ground of a world. `cell_x` and `cell_z` are the CELL-wide square it lies
/// in, so what lies near a point is read from the squares around it alone.
#[spacetimedb::table(
    accessor = world_item,
    public,
    index(accessor = by_cell, btree(columns = [world_id, cell_x, cell_z]))
)]
pub struct WorldItem {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub world_id: u32,
    pub cell_x: i32,
    pub cell_z: i32,
    /// Where it rests, in blocks: x east, y up (the top of the block under it), z south.
    pub x: f64,
    pub y: f64,
    pub z: f64,
    /// The item type's ID, such as `voxeltech:torch`.
    pub item: String,
    pub count: u32,
    pub dropped_at: Timestamp,
    /// The player who threw it, who cannot pick it back up before `thrower_waits_until`; `None` when nobody threw it.
    pub thrower: Option<Identity>,
    pub thrower_waits_until: Timestamp,
}

/// Puts `count` of an item in a world at `at` (blocks), thrown by `thrower` if anyone: it falls straight down onto
/// the first solid block below, or stays at `at` where that land is not stored. Landing within MERGE of the same
/// item, it joins that pile when the two fit in one stack. Every source of items lying in the world calls this.
pub fn spawn(ctx: &ReducerContext, world_id: u32, at: [f64; 3], item: &str, count: u32, thrower: Option<Identity>) {
    let rest = [at[0], resting_height(ctx, world_id, at), at[2]];
    let thrower_waits_until = ctx.timestamp + TimeDuration::from(THROWER_WAIT);
    match pile_to_join(ctx, world_id, rest, item, count) {
        Some(pile) => {
            let count = pile.count + count;
            ctx.db.world_item().id().update(WorldItem { count, dropped_at: ctx.timestamp, thrower, thrower_waits_until, ..pile });
        }
        None => {
            let [cell_x, cell_z] = cell_of(rest);
            let [x, y, z] = rest;
            let row = WorldItem {
                id: 0,
                world_id,
                cell_x,
                cell_z,
                x,
                y,
                z,
                item: item.to_string(),
                count,
                dropped_at: ctx.timestamp,
                thrower,
                thrower_waits_until,
            };
            ctx.db.world_item().insert(row);
        }
    }
    despawn::keep_running(ctx);
}

/// The same item lying within MERGE of `at` that `count` more still fit on, in one stack.
fn pile_to_join(ctx: &ReducerContext, world_id: u32, at: [f64; 3], item: &str, count: u32) -> Option<WorldItem> {
    let largest = content().item(item)?.stack;
    lying_near(ctx, world_id, at)
        .into_iter()
        .find(|pile| pile.item == item && pile.count + count <= largest && distance_squared(pile, at) <= MERGE * MERGE)
}

/// The items lying in the 3 by 3 cells around `at`: every item within CELL of it, and some farther.
fn lying_near(ctx: &ReducerContext, world_id: u32, at: [f64; 3]) -> Vec<WorldItem> {
    let [cell_x, cell_z] = cell_of(at);
    let cells = (cell_x - 1..=cell_x + 1).flat_map(|x| (cell_z - 1..=cell_z + 1).map(move |z| (x, z)));
    cells.flat_map(|(x, z)| ctx.db.world_item().by_cell().filter((world_id, x, z))).collect()
}

fn cell_of([x, _, z]: [f64; 3]) -> [i32; 2] {
    [x, z].map(|value| (value / CELL).floor() as i32)
}

fn distance_squared(item: &WorldItem, at: [f64; 3]) -> f64 {
    (item.x - at[0]).powi(2) + (item.y - at[1]).powi(2) + (item.z - at[2]).powi(2)
}

/// Removes every item lying in a world, as its map is replaced.
pub fn remove_all_in(ctx: &ReducerContext, world_id: u32) {
    ctx.db.world_item().world_id().delete(world_id);
}
