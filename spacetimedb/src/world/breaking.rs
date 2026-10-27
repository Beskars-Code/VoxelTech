//! Breaking takes time: the game calls `start_breaking` when a player starts
//! on a block, and `break_block` when the time is up, so the server can tell a
//! break that came too soon. The server decides the time, what the block drops
//! and the tool's wear from content's rules (`content::break_time`,
//! `content::harvests`), with the tool the player holds.

use content::{Hardness, break_time, harvests};
use spacetimedb::{Identity, ReducerContext, Table, Timestamp};

use super::body::center_of;
use super::edit::within_reach;
use super::footprint::{Whole, whole_at};
use crate::items::{HeldTool, held_tool};
use crate::world_items::spawn_loot;

/// How much of a block's break time must have passed since the player started breaking it: their game's clock and
/// the server's do not agree exactly.
const BREAK_SHARE: f64 = 0.8;
/// Seconds of slack on top, for the time the two requests take to arrive.
const LATENCY_SLACK: f64 = 0.15;
/// The least share of the break time that must pass, whatever the slack: without it, a block that breaks in under
/// LATENCY_SLACK / BREAK_SHARE seconds (dirt with a good shovel) could be broken at once.
const MIN_SHARE: f64 = 0.5;

/// The block each player is breaking now, and since when. Private: only the server reads it.
#[spacetimedb::table(accessor = breaking, index(accessor = by_position, btree(columns = [world_id, x, y, z])))]
pub struct Breaking {
    #[primary_key]
    pub player: Identity,
    pub world_id: u32,
    pub x: i64,
    pub y: i64,
    pub z: i64,
    pub started_at: Timestamp,
}

/// The caller starts breaking the block one of whose cells is at (x, y, z), which must be within their reach.
#[spacetimedb::reducer]
pub fn start_breaking(ctx: &ReducerContext, x: i64, y: i64, z: i64) -> Result<(), String> {
    let at = [x, y, z];
    let world_id = within_reach(ctx, at)?.world_id;
    if whole_at(ctx, world_id, at).is_none() {
        return Err("there is no block there".to_string());
    }
    let row = Breaking { player: ctx.sender(), world_id, x, y, z, started_at: ctx.timestamp };
    if ctx.db.breaking().player().find(ctx.sender()).is_some() {
        ctx.db.breaking().player().update(row);
    } else {
        ctx.db.breaking().insert(row);
    }
    Ok(())
}

/// Forgets what the caller was breaking, once they broke it.
pub(super) fn stop_breaking(ctx: &ReducerContext) {
    ctx.db.breaking().player().delete(ctx.sender());
}

/// Forgets what anyone was breaking at these cells of a world, once a block there went or came: time spent on the
/// old block does not count toward the new one.
pub(super) fn forget_breaking_at(ctx: &ReducerContext, world_id: u32, cells: &[[i64; 3]]) {
    for &[x, y, z] in cells {
        ctx.db.breaking().by_position().delete((world_id, x, y, z));
    }
}

/// Forgets what anyone was breaking in a world, as its map is replaced.
pub(super) fn forget_breaking_in(ctx: &ReducerContext, world_id: u32) {
    ctx.db.breaking().by_position().delete(world_id);
}

/// A block a survival player may break now, and the tool they break it with.
pub(super) struct SurvivalBreak {
    tool: Option<HeldTool>,
    harvests: bool,
}

/// Checks the caller, in survival, may break `whole` now with what is in their hotbar slot: it is not unbreakable,
/// and when it takes time they started breaking it long enough ago.
pub(super) fn check_break(ctx: &ReducerContext, world_id: u32, whole: &Whole, hotbar_slot: u32) -> Result<SurvivalBreak, String> {
    let tool = held_tool(ctx, ctx.sender(), hotbar_slot)?;
    let held = tool.as_ref().map(|held| held.tool);
    let harvest = whole.variant.harvest.as_ref();
    let Hardness::Seconds(seconds) = break_time(whole.block.hardness, harvest, held) else {
        return Err(format!("{} cannot be broken", whole.block.name));
    };
    if seconds > 0.0 {
        check_started(ctx, world_id, whole, seconds)?;
    }
    let drops = harvests(harvest, held);
    // A block that breaks at once (a plant, a torch) does not wear the tool.
    let tool = tool.filter(|_| seconds > 0.0);
    Ok(SurvivalBreak { harvests: drops, tool })
}

/// Refuses a break that came too soon: the caller must have started on this block at least BREAK_SHARE of its
/// `seconds` ago, less LATENCY_SLACK, and never less than MIN_SHARE of it.
fn check_started(ctx: &ReducerContext, world_id: u32, whole: &Whole, seconds: f32) -> Result<(), String> {
    let on_this_block = |row: &Breaking| row.world_id == world_id && whole.cells().iter().any(|(_, cell)| *cell == [row.x, row.y, row.z]);
    let row = ctx.db.breaking().player().find(ctx.sender()).filter(on_this_block).ok_or("you have not started breaking that block")?;
    let micros = ctx.timestamp.to_micros_since_unix_epoch() - row.started_at.to_micros_since_unix_epoch();
    let required = (f64::from(seconds) * BREAK_SHARE - LATENCY_SLACK).max(f64::from(seconds) * MIN_SHARE);
    if (micros as f64 / 1_000_000.0) < required {
        return Err("you broke that block too fast".to_string());
    }
    Ok(())
}

impl SurvivalBreak {
    /// Once the block is gone: what it drops falls from where it was, when the tool harvests it, and the tool wears
    /// when the block took time to break.
    pub(super) fn finish(self, ctx: &ReducerContext, world_id: u32, whole: &Whole) {
        if self.harvests {
            spawn_loot(ctx, world_id, center_of(whole.origin), &whole.variant.drops);
        }
        if let Some(tool) = self.tool {
            tool.use_once(ctx);
        }
    }
}
