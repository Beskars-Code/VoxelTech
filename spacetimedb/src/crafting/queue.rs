//! The crafting queue's clock. A player's first job has a timer for its craft
//! in progress; when it fires, the result goes to the player and the next
//! craft, or the next job, starts.

use std::time::Duration;

use content::Recipe;
use spacetimedb::{Identity, ReducerContext, ScheduleAt, Table, TimeDuration, Timestamp};

use super::{CraftJob, craft_job};
use crate::definitions::content;
use crate::items::give_items;

/// How long a result that does not fit waits before the queue tries again.
const RETRY: Duration = Duration::from_secs(1);

#[spacetimedb::table(accessor = craft_timer, scheduled(finish_craft))]
pub struct CraftTimer {
    #[primary_key]
    #[auto_inc]
    scheduled_id: u64,
    scheduled_at: ScheduleAt,
    /// The job whose craft is due. A cancelled job's timer finds nothing to do.
    job: u64,
}

/// Puts a job at the end of a player's queue, and starts it when the queue was empty. Gives its ID.
pub(super) fn add_job(ctx: &ReducerContext, owner: Identity, recipe: &Recipe, times: u32) -> u64 {
    let jobs: Vec<CraftJob> = ctx.db.craft_job().owner().filter(owner).collect();
    let position = jobs.iter().map(|job| job.position + 1).max().unwrap_or(0);
    let job = ctx.db.craft_job().insert(CraftJob { id: 0, owner, recipe: recipe.id.to_string(), remaining: times, position, done_at: None });
    let id = job.id;
    if jobs.is_empty() {
        start_craft(ctx, job);
    }
    id
}

/// Removes a job; when it was the one in progress, the next job starts.
pub(super) fn end_job(ctx: &ReducerContext, job: CraftJob) {
    ctx.db.craft_job().id().delete(job.id);
    super::inputs::forget(ctx, job.id);
    if job.done_at.is_none() {
        return;
    }
    let next = ctx.db.craft_job().owner().filter(job.owner).min_by_key(|waiting| waiting.position);
    if let Some(next) = next {
        start_craft(ctx, next);
    }
}

/// Gives the result of a craft that is done, then starts the next one. When
/// the result does not fit, the job keeps it and tries again shortly.
/// Only the timer may call this.
#[spacetimedb::reducer]
pub fn finish_craft(ctx: &ReducerContext, timer: CraftTimer) -> Result<(), String> {
    if ctx.sender() != ctx.database_identity() {
        return Err("only the crafting queue finishes crafts".to_string());
    }
    let Some(job) = ctx.db.craft_job().id().find(timer.job) else {
        return Ok(());
    };
    let Some(recipe) = content().recipe(&job.recipe) else {
        log::warn!("dropping a craft of {}, a recipe that no longer exists", job.recipe);
        end_job(ctx, job);
        return Ok(());
    };
    if give_items(ctx, job.owner, &recipe.result.item, recipe.result.count, 0).is_err() {
        schedule(ctx, job.id, ctx.timestamp + RETRY);
    } else if job.remaining > 1 {
        start_craft(ctx, CraftJob { remaining: job.remaining - 1, ..job });
    } else {
        end_job(ctx, job);
    }
    Ok(())
}

/// Starts the next craft of a job: it is done one recipe time from now.
fn start_craft(ctx: &ReducerContext, job: CraftJob) {
    // A recipe removed since the job was queued takes no time: `finish_craft` drops it.
    let seconds = content().recipe(&job.recipe).map_or(0.0, |recipe| recipe.seconds);
    let done_at = ctx.timestamp + TimeDuration::from_micros((f64::from(seconds) * 1_000_000.0).round() as i64);
    let job = ctx.db.craft_job().id().update(CraftJob { done_at: Some(done_at), ..job });
    schedule(ctx, job.id, done_at);
}

fn schedule(ctx: &ReducerContext, job: u64, at: Timestamp) {
    ctx.db.craft_timer().insert(CraftTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Time(at), job });
}
