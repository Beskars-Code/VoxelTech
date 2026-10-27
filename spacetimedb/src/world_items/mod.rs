//! Items lying in the world: dropped by a player (`drop_item`), what a broken
//! block or a killed creature drops (`loot.rs`), and what a removed chest or
//! furnace held. Each source makes one call to `spawn`, which lets the item
//! fall onto the ground and joins it to the nearest pile of the same item
//! lying near. A pile holds up to `u32::MAX`. A player picks up what lies near
//! their feet as they move (`pickup.rs`), and what nobody picks up goes after
//! five minutes (`despawn.rs`).

mod despawn;
mod drop;
mod loot;
mod pickup;

pub use loot::spawn_loot;
pub use pickup::pick_up_near;

use std::time::Duration;

use spacetimedb::{Identity, ReducerContext, Table, TimeDuration, Timestamp};

use crate::world::resting_height;

/// How long the player who threw an item waits before they can pick it back up; everyone else may at once.
const THROWER_WAIT: Duration = Duration::from_secs(2);
/// The side of the square cells items are found by, in blocks: wider than any reach around a point.
const CELL: f64 = 4.0;
/// How close a new item must land to a pile of the same item (at the same wear) to join it, in blocks.
const MERGE: f64 = 3.0;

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
    /// How many uses of a tool's durability are spent; 0 for anything else.
    #[default(0)]
    pub wear: u32,
}

/// Puts `count` of an item at `wear` (0 unless it is a used tool) in a world at `at` (blocks), thrown by `thrower`
/// if anyone: it falls straight down onto the first solid block below, or stays at `at` where that land is not
/// stored. Landing within MERGE of a pile of the same item at the same wear that is not full, it joins the nearest,
/// up to the most one pile counts (`u32::MAX`); the rest starts a new pile where it lands, so no item is lost. Every
/// source of items lying in the world calls this.
pub fn spawn(ctx: &ReducerContext, world_id: u32, at: [f64; 3], item: &str, count: u32, wear: u32, thrower: Option<Identity>) {
    let rest = [at[0], resting_height(ctx, world_id, at), at[2]];
    let thrower_waits_until = ctx.timestamp + TimeDuration::from(THROWER_WAIT);
    let mut left = count;
    if let Some(pile) = pile_to_join(ctx, world_id, rest, item, wear) {
        let joined = left.min(u32::MAX - pile.count);
        left -= joined;
        ctx.db.world_item().id().update(WorldItem { count: pile.count + joined, dropped_at: ctx.timestamp, thrower, thrower_waits_until, ..pile });
    }
    if left > 0 {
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
            count: left,
            dropped_at: ctx.timestamp,
            thrower,
            thrower_waits_until,
            wear,
        };
        ctx.db.world_item().insert(row);
    }
    despawn::keep_running(ctx);
}

/// The nearest pile of the same item at the same wear lying within MERGE of `at` with room left.
fn pile_to_join(ctx: &ReducerContext, world_id: u32, at: [f64; 3], item: &str, wear: u32) -> Option<WorldItem> {
    lying_near(ctx, world_id, at)
        .into_iter()
        .filter(|pile| pile.item == item && pile.wear == wear && pile.count < u32::MAX && distance_squared(pile, at) <= MERGE * MERGE)
        .min_by(|one, other| distance_squared(one, at).total_cmp(&distance_squared(other, at)))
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
