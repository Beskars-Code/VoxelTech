//! What each queued craft took from the grid. A recipe taking a tag (`#c:planks`)
//! takes whichever of its items the grid held, so cancelling gives back those
//! items, not whatever the recipe names.

use content::GridItems;
use spacetimedb::{ReducerContext, Table};

/// One item a job's crafts each took, and how many of it. Private: only the server reads it.
#[spacetimedb::table(accessor = craft_job_item)]
pub struct CraftJobItem {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub job: u64,
    pub item: String,
    /// How many each craft took: one per grid cell holding it.
    pub per_craft: u32,
}

/// Records what one craft of a job takes from a grid holding `grid`.
pub(super) fn record(ctx: &ReducerContext, job: u64, grid: &GridItems) {
    let mut counts: Vec<(&str, u32)> = Vec::new();
    for item in grid.iter().flatten() {
        match counts.iter_mut().find(|(known, _)| known == item) {
            Some((_, count)) => *count += 1,
            None => counts.push((item, 1)),
        }
    }
    for (item, per_craft) in counts {
        ctx.db.craft_job_item().insert(CraftJobItem { id: 0, job, item: item.to_string(), per_craft });
    }
}

/// What each craft of a job took, as items and counts; empty for a job queued before this was recorded.
pub(super) fn taken(ctx: &ReducerContext, job: u64) -> Vec<(String, u32)> {
    ctx.db.craft_job_item().job().filter(job).map(|row| (row.item, row.per_craft)).collect()
}

pub(super) fn forget(ctx: &ReducerContext, job: u64) {
    ctx.db.craft_job_item().job().delete(job);
}
