//! Crafting: players make items from other items with the recipes in
//! `definitions/recipes/`, in their 3x3 crafting grid. What the grid holds
//! decides the recipe (`content::Content::match_grid`); a request takes the
//! grid's items at once and joins the player's queue, which makes one craft
//! at a time (`queue.rs`). A recipe cell may take any item of a tag
//! (`#c:planks`); each job remembers what it took (`inputs.rs`). A `hand`
//! recipe crafts anywhere; a `workbench` recipe only at a placed workbench
//! within the player's reach, given as `bench` (its `block_entity` ID; 0 is the
//! inventory's grid). A new station is a new `Station` in `crates/content` and
//! its check in `check_station`.

mod fill;
mod inputs;
mod queue;

use content::{Recipe, Station};
use spacetimedb::{Identity, ReducerContext, Timestamp, ViewContext};

use crate::definitions::content;
use crate::items::{CraftingGrid, give_items, return_grid, return_what_fits};
use crate::machines::at_workbench;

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
/// from every occupied cell, all of them now. `bench` is the workbench you
/// craft at (its `block_entity` ID), 0 in the inventory: a workbench recipe
/// needs one within your reach.
#[spacetimedb::reducer]
pub fn craft_grid(ctx: &ReducerContext, all: bool, bench: u64) -> Result<(), String> {
    let grid = CraftingGrid::of(ctx, ctx.sender())?;
    let recipe = content().match_grid(&grid.items()).ok_or("what is in your crafting grid makes nothing")?;
    check_station(ctx, recipe, bench)?;
    let times = if all { grid.crafts_allowed() } else { 1 };
    let job = queue::add_job(ctx, ctx.sender(), recipe, times);
    inputs::record(ctx, job, &grid.items());
    grid.take_from_each(ctx, times);
    Ok(())
}

/// Puts a recipe's items in your crafting grid from your backpack and hotbar:
/// one set, or with `all` as many as you carry (each cell up to a full
/// stack). A cell taking a tag gets one of its items, the kind you carry most first (`fill.rs`). What was
/// in the grid goes back first; refused when it does not fit, or when you lack even one set. `bench` is as for
/// `craft_grid`.
#[spacetimedb::reducer]
pub fn fill_grid(ctx: &ReducerContext, recipe: String, all: bool, bench: u64) -> Result<(), String> {
    let player = ctx.sender();
    let recipe = recipe_here(ctx, &recipe, bench)?;
    return_grid(ctx, player)?;
    // A missing ingredient returns an error, which undoes everything above.
    fill::fill(ctx, player, recipe, all)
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
    for (item, per_craft) in taken(ctx, &job) {
        give_items(ctx, job.owner, &item, per_craft * job.remaining, 0).map_err(|reason| format!("no room to give the ingredients back: {reason}"))?;
    }
    queue::end_job(ctx, job);
    Ok(())
}

/// What each craft of a job took. A job queued before that was recorded gives back its recipe's items (a tag's
/// first), and one whose recipe was removed since gives nothing.
fn taken(ctx: &ReducerContext, job: &CraftJob) -> Vec<(String, u32)> {
    let recorded = inputs::taken(ctx, job.id);
    if !recorded.is_empty() {
        return recorded;
    }
    let ingredients = content().recipe(&job.recipe).map(|recipe| recipe.shape.ingredients()).unwrap_or_default();
    ingredients.into_iter().map(|(ingredient, cells)| (ingredient.items()[0].clone(), cells)).collect()
}

/// A recipe the caller can make where they are, at `bench` (0 for none).
fn recipe_here(ctx: &ReducerContext, id: &str, bench: u64) -> Result<&'static Recipe, String> {
    let recipe = content().recipe(id).ok_or_else(|| format!("there is no recipe {id}"))?;
    check_station(ctx, recipe, bench)?;
    Ok(recipe)
}

/// Whether the caller can make a recipe where they are: a hand recipe anywhere, a workbench recipe only when `bench`
/// is a placed workbench within their reach.
fn check_station(ctx: &ReducerContext, recipe: &Recipe, bench: u64) -> Result<(), String> {
    match recipe.station {
        Station::Hand => Ok(()),
        Station::Workbench if at_workbench(ctx, bench) => Ok(()),
        Station::Workbench => Err("that recipe needs a workbench".to_string()),
    }
}
