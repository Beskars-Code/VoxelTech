//! A machine at work: one recipe at a time, its public `machine` row showing which and until when. A run starts
//! when the machine is idle, its inputs take a recipe whose outputs fit and it has power (`power.rs`); one-shot
//! timers then wake it when the run is done or its power runs out, whichever comes first. A timer acts only when
//! its time is still the row's next step, and acting always moves that step later or stops the run, so a timer
//! left from an older plan, or one run twice, changes nothing. A run whose inputs a player took away stops at once,
//! its progress lost.

use content::MachineRecipe;
use spacetimedb::{ReducerContext, ScheduleAt, Table, Timestamp};

use super::slots::MachineSlots;
use super::{Machine, block_container, duration, machine, power};
use crate::definitions::content;

/// The next step of one machine's work. Only the server reads it.
#[spacetimedb::table(accessor = machine_timer, scheduled(run_machine))]
pub struct MachineTimer {
    #[primary_key]
    #[auto_inc]
    scheduled_id: u64,
    scheduled_at: ScheduleAt,
    /// The machine's `block_entity` ID.
    #[index(btree)]
    entity: u64,
}

/// A new machine's row: idle and cold.
pub(super) fn idle(entity: u64) -> Machine {
    let never = Timestamp::UNIX_EPOCH;
    Machine { entity, recipe: String::new(), started_at: never, done_at: never, burn_started: never, burn_until: never }
}

/// Forgets a machine's row and timers; nothing for an entity that is no machine.
pub(super) fn forget(ctx: &ReducerContext, entity: u64) {
    if ctx.db.machine().entity().delete(entity) {
        ctx.db.machine_timer().entity().delete(entity);
    }
}

/// After a player changed what one of a placed block's containers holds: its machine, if it is one, looks at its
/// slots again.
pub fn slots_changed(ctx: &ReducerContext, container: u64) {
    if let Some(row) = ctx.db.block_container().container().find(container) {
        wake(ctx, row.entity);
    }
}

/// Brings a machine's work up to date with its slots: a run that can no longer go stops, and an idle machine starts
/// the recipe its inputs take when it can.
fn wake(ctx: &ReducerContext, entity: u64) {
    let (Some(row), Some(machine)) = (ctx.db.machine().entity().find(entity), MachineSlots::of(ctx, entity)) else { return };
    if running(&row).is_some_and(|recipe| machine.can_run(ctx, recipe)) {
        return;
    }
    let woken = start_if_able(ctx, &machine, stopped(row.clone()));
    if woken != row {
        ctx.db.machine().entity().update(woken);
    }
}

/// Runs the next step of a machine's work: the run is done, or its power ran out first. Only the server's scheduler
/// calls it.
#[spacetimedb::reducer]
pub fn run_machine(ctx: &ReducerContext, timer: MachineTimer) -> Result<(), String> {
    if ctx.sender() != ctx.database_identity() {
        return Err("only the server runs machines".to_string());
    }
    let (Some(row), Some(machine)) = (ctx.db.machine().entity().find(timer.entity), MachineSlots::of(ctx, timer.entity)) else { return Ok(()) };
    if row.recipe.is_empty() || timer.scheduled_at != ScheduleAt::Time(next_step(&row, &machine)) {
        return Ok(());
    }
    let row = if row.done_at <= power::runs_out(&row, machine.power()) { finish(ctx, &machine, row) } else { keep_going(ctx, &machine, row) };
    ctx.db.machine().entity().update(row);
    Ok(())
}

/// The run is done: when its inputs still take its recipe and its outputs fit, they become its outputs. Then the
/// machine starts again if it can, on the power left.
fn finish(ctx: &ReducerContext, machine: &MachineSlots, row: Machine) -> Machine {
    if let Some(recipe) = running(&row)
        && machine.can_run(ctx, recipe)
    {
        machine.run(ctx, recipe);
    }
    start_if_able(ctx, machine, stopped(row))
}

/// The power ran out before the run was done: it goes on with more power (the next fuel item), else it stops.
fn keep_going(ctx: &ReducerContext, machine: &MachineSlots, row: Machine) -> Machine {
    let can_run = running(&row).is_some_and(|recipe| machine.can_run(ctx, recipe));
    let Some(powered) = can_run.then(|| power::powered(ctx, machine, &row)).flatten() else { return stopped(row) };
    schedule(ctx, &powered, machine);
    powered
}

/// Starts the recipe an idle machine's inputs take, when its outputs fit and the machine has power (lighting fuel
/// if it must); otherwise the machine stays as it is.
fn start_if_able(ctx: &ReducerContext, machine: &MachineSlots, row: Machine) -> Machine {
    let Some(recipe) = machine.recipe_to_run(ctx) else { return row };
    let Some(powered) = power::powered(ctx, machine, &row) else { return row };
    let now = ctx.timestamp;
    let started = Machine { recipe: recipe.id.to_string(), started_at: now, done_at: now + duration(recipe.seconds), ..powered };
    schedule(ctx, &started, machine);
    started
}

/// The recipe a machine runs, `None` when idle (or its recipe is gone from the definitions).
fn running(row: &Machine) -> Option<&'static MachineRecipe> {
    if row.recipe.is_empty() {
        return None;
    }
    content().machine_recipe(&row.recipe)
}

/// The row with no run: what was done of it is lost. Its power keeps going.
fn stopped(row: Machine) -> Machine {
    Machine { recipe: String::new(), ..row }
}

/// When a running machine's next step comes: its run done, or its power out, whichever is first.
fn next_step(row: &Machine, machine: &MachineSlots) -> Timestamp {
    row.done_at.min(power::runs_out(row, machine.power()))
}

fn schedule(ctx: &ReducerContext, row: &Machine, machine: &MachineSlots) {
    let timer = MachineTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Time(next_step(row, machine)), entity: row.entity };
    ctx.db.machine_timer().insert(timer);
}
