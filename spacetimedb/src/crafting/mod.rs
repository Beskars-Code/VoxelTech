//! Crafting: players make items from other items with the recipes in
//! `definitions/recipes/`, in their 3x3 crafting grid. What the grid holds
//! decides the recipe (`content::Content::match_grid`); a request takes the
//! grid's items at once and joins the player's queue, which makes one craft
//! at a time (`queue.rs`). Only `hand` recipes exist so far: a workbench is a
//! new `Station` in `crates/content` and its own check in `check_station`.

mod queue;

use content::{Recipe, Station};
use spacetimedb::{Identity, ReducerContext, Timestamp, ViewContext};

use crate::definitions::content;
use crate::items::{CraftingGrid, count_carried, give_items, put_in_grid, return_grid, return_what_fits, take_carried};

/// Crafts a player asked for, made one after another. Private: each player
/// reads only their own queue through the `my_craft_job` view.
#[spacetimedb::table(accessor = craft_job)]
pub struct CraftJob {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub owner: Identity,
    /// The recipe's ID, such as `voxeltech:oak_planks`.
    pub recipe: String,
    /// Crafts still to make, counting the one in progress.
    pub remaining: u32,
    /// A player's jobs run in this order, lowest first.
    pub position: u64,
    /// When the craft in progress is done; `None` while the job waits behind
    /// another. Already past while its result waits for room.
    pub done_at: Option<Timestamp>,
}

/// The crafting queue of whoever is asking.
#[spacetimedb::view(accessor = my_craft_job, public)]
fn my_craft_job(ctx: &ViewContext) -> Vec<CraftJob> {
    ctx.db.craft_job().owner().filter(ctx.sender()).collect()
}

/// Queues crafts of what your crafting grid makes: one, or with `all` as many
/// as it allows (its smallest stack, up to 64). Each craft takes one item
/// from every occupied cell, all of them now.
#[spacetimedb::reducer]
pub fn craft_grid(ctx: &ReducerContext, all: bool) -> Result<(), String> {
    let grid = CraftingGrid::of(ctx, ctx.sender())?;
    let recipe = content().match_grid(&grid.items()).ok_or("what is in your crafting grid makes nothing")?;
    check_station(recipe)?;
    let times = if all { grid.crafts_allowed() } else { 1 };
    grid.take_from_each(ctx, times);
    queue::add_job(ctx, ctx.sender(), recipe, times);
    Ok(())
}

/// Puts a recipe's items in your crafting grid from your backpack and hotbar:
/// one set, or with `all` as many as you carry (each cell up to a full
/// stack). What was in the grid goes back first; refused when it does not
/// fit, or when you lack even one set.
#[spacetimedb::reducer]
pub fn fill_grid(ctx: &ReducerContext, recipe: String, all: bool) -> Result<(), String> {
    let player = ctx.sender();
    let recipe = hand_recipe(&recipe)?;
    return_grid(ctx, player)?;
    let sets = if all { most_sets(ctx, player, recipe)? } else { 1 };
    // A missing ingredient returns an error, which undoes everything above.
    for (item, cells) in recipe.shape.ingredients() {
        take_carried(ctx, player, item, cells * sets)?;
    }
    put_in_grid(ctx, player, &recipe.shape.layout(), sets)
}

/// Puts what is in your crafting grid back in your backpack, then your
/// hotbar. What does not fit stays in the grid.
#[spacetimedb::reducer]
pub fn empty_grid(ctx: &ReducerContext) -> Result<(), String> {
    return_what_fits(ctx, ctx.sender())
}

/// Cancels one of your jobs: the crafts not made yet give their ingredients
/// back. Refused when they do not fit in your hotbar and backpack.
#[spacetimedb::reducer]
pub fn cancel_craft(ctx: &ReducerContext, job: u64) -> Result<(), String> {
    let job = ctx.db.craft_job().id().find(job).ok_or("there is no such craft")?;
    if job.owner != ctx.sender() {
        return Err("that craft is not yours".to_string());
    }
    // A recipe removed since the job started has nothing to give back.
    let ingredients = content().recipe(&job.recipe).map(|recipe| recipe.shape.ingredients()).unwrap_or_default();
    for (item, cells) in ingredients {
        give_items(ctx, job.owner, item, cells * job.remaining).map_err(|reason| format!("no room to give the ingredients back: {reason}"))?;
    }
    queue::end_job(ctx, job);
    Ok(())
}

/// The most sets of a recipe's items a player carries, each cell holding at
/// most one full stack; at least 1, so lacking a set is refused when taking it.
fn most_sets(ctx: &ReducerContext, player: Identity, recipe: &Recipe) -> Result<u32, String> {
    let mut most = u32::MAX;
    for (item, cells) in recipe.shape.ingredients() {
        let stack = content().item(item).map_or(1, |found| found.stack);
        most = most.min(count_carried(ctx, player, item)? / cells).min(stack);
    }
    Ok(most.max(1))
}

/// A recipe the caller can make with their hands.
fn hand_recipe(id: &str) -> Result<&'static Recipe, String> {
    let recipe = content().recipe(id).ok_or_else(|| format!("there is no recipe {id}"))?;
    check_station(recipe)?;
    Ok(recipe)
}

/// Whether the caller can make a recipe where they are.
fn check_station(recipe: &Recipe) -> Result<(), String> {
    match recipe.station {
        Station::Hand => Ok(()),
    }
}
