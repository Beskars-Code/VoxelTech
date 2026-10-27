//! Picking up items: a player takes what lies near their feet each time their game reports where they are.

use spacetimedb::{Identity, ReducerContext};

use super::{WorldItem, distance_squared, lying_near, world_item};
use crate::items::give_what_fits;

/// How close to a player's feet an item must lie for them to pick it up, in blocks.
const REACH: f64 = 1.5;

/// Gives a player the items lying within REACH of their feet, hotbar first, then backpack. What does not fit stays
/// on the ground, fewer; items the player threw stay until their wait is over.
pub fn pick_up_near(ctx: &ReducerContext, player: Identity, world_id: u32, feet: [f64; 3]) {
    let near: Vec<WorldItem> = lying_near(ctx, world_id, feet).into_iter().filter(|item| can_pick_up(ctx, player, feet, item)).collect();
    for item in near {
        pick_up(ctx, player, item);
    }
}

fn can_pick_up(ctx: &ReducerContext, player: Identity, feet: [f64; 3], item: &WorldItem) -> bool {
    let waiting = item.thrower == Some(player) && ctx.timestamp < item.thrower_waits_until;
    distance_squared(item, feet) <= REACH * REACH && !waiting
}

/// Gives what fits of one item lying in the world. An item type removed since it was dropped stays until it despawns.
fn pick_up(ctx: &ReducerContext, player: Identity, item: WorldItem) {
    let Ok(left) = give_what_fits(ctx, player, &item.item, item.count, item.wear) else {
        return;
    };
    if left == 0 {
        ctx.db.world_item().id().delete(item.id);
    } else if left < item.count {
        ctx.db.world_item().id().update(WorldItem { count: left, ..item });
    }
}
