//! What a broken block or a killed creature leaves on the ground: its `drops`, each entry rolled on its own.

use content::ItemDrop;
use spacetimedb::ReducerContext;

use super::spawn;

/// Rolls each of `drops` and lets what it gives fall from `at` (blocks), new and thrown by nobody.
pub fn spawn_loot(ctx: &ReducerContext, world_id: u32, at: [f64; 3], drops: &[ItemDrop]) {
    for entry in drops {
        let count = entry.roll(ctx.random(), ctx.random());
        if count > 0 {
            spawn(ctx, world_id, at, &entry.item, count, 0, None);
        }
    }
}
