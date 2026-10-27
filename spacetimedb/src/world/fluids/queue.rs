//! The fluid cells waiting to step, and the timer that steps them. A change wakes the fluid cells beside
//! it, each due after its fluid's `step_ms`; the timer runs every tenth of a second while any wait, steps
//! the due ones (`crates/fluids`), writes their changes and wakes the cells around those. Once nothing
//! changes nothing is waiting, and the timer stops. Rows survive a server restart.

use std::collections::{BTreeMap, HashSet};
use std::sync::LazyLock;
use std::time::Duration;

use fluids::Rules;
use spacetimedb::{ReducerContext, ScheduleAt, Table, TimeDuration};

use super::grid::{FluidPalette, Grid};
use crate::definitions::content;
use crate::world::hanging::break_hanging;
use crate::world::world_type_of;

/// How often the timer runs while cells wait, and the most cells one run steps.
const EVERY: Duration = Duration::from_millis(100);
const MOST_PER_RUN: usize = 256;

const AROUND: [[i64; 3]; 7] = [[0, 0, 0], [1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]];

pub(super) static RULES: LazyLock<Rules> = LazyLock::new(|| Rules::new(content()));

/// A fluid cell waiting to step. Only the server reads it.
#[spacetimedb::table(accessor = fluid_wake)]
pub struct FluidWake {
    /// The world and position, so a cell waits once however often it is woken.
    #[primary_key]
    cell: String,
    world_id: u32,
    x: i64,
    y: i64,
    z: i64,
    /// When it steps, in microseconds since the Unix epoch.
    #[index(btree)]
    due: i64,
}

/// Only the server reads it.
#[spacetimedb::table(accessor = fluid_timer, scheduled(flow_fluids))]
pub struct FluidTimer {
    #[primary_key]
    #[auto_inc]
    scheduled_id: u64,
    scheduled_at: ScheduleAt,
}

/// Wakes the cell at `at` to step `delay` from now, or sooner if it already waits for sooner.
pub(super) fn wake(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3], delay: Duration) {
    let due = (ctx.timestamp + TimeDuration::from(delay)).to_micros_since_unix_epoch();
    let cell = format!("{world_id}:{x}:{y}:{z}");
    match ctx.db.fluid_wake().cell().find(&cell) {
        Some(waiting) if waiting.due <= due => {}
        Some(waiting) => {
            ctx.db.fluid_wake().cell().update(FluidWake { due, ..waiting });
        }
        None => {
            ctx.db.fluid_wake().insert(FluidWake { cell, world_id, x, y, z, due });
        }
    }
    if ctx.db.fluid_timer().count() == 0 {
        ctx.db.fluid_timer().insert(FluidTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Interval(TimeDuration::from(EVERY)) });
    }
}

/// Steps every fluid cell that is due, oldest first, then stops the timer once none waits. Only the
/// server's scheduler calls it.
#[spacetimedb::reducer]
pub fn flow_fluids(ctx: &ReducerContext, timer: FluidTimer) -> Result<(), String> {
    if ctx.sender() != ctx.database_identity() {
        return Err("only the server flows fluids".to_string());
    }
    let now = ctx.timestamp.to_micros_since_unix_epoch();
    let due: Vec<FluidWake> = ctx.db.fluid_wake().due().filter(i64::MIN..=now).take(MOST_PER_RUN).collect();
    let mut by_world: BTreeMap<u32, Vec<[i64; 3]>> = BTreeMap::new();
    for row in due {
        ctx.db.fluid_wake().cell().delete(&row.cell);
        by_world.entry(row.world_id).or_default().push([row.x, row.y, row.z]);
    }
    if !by_world.is_empty() {
        let palette = FluidPalette::new(ctx, &RULES);
        for (world_id, cells) in by_world {
            flow_in_world(ctx, world_id, &cells, &palette)?;
        }
    }
    if ctx.db.fluid_wake().count() == 0 {
        ctx.db.fluid_timer().scheduled_id().delete(timer.scheduled_id);
    }
    Ok(())
}

/// Steps the cells of one world in order, each seeing the changes of those before it, then stores them.
fn flow_in_world(ctx: &ReducerContext, world_id: u32, cells: &[[i64; 3]], palette: &FluidPalette) -> Result<(), String> {
    let world_type = world_type_of(ctx, world_id)?;
    let grid = Grid::new(ctx, world_id, world_type, &RULES, palette);
    let mut woken = HashSet::new();
    let mut washed_away = Vec::new();
    for &at in cells {
        for change in fluids::step(&RULES, &grid, at) {
            let plant = grid.holds_plant(change.at);
            if !grid.apply(change.at, &change.becomes) {
                continue;
            }
            if plant {
                washed_away.push(change.at);
            }
            wake_changed(ctx, world_id, &grid, change.at, &mut woken);
        }
    }
    grid.save();
    // What stood on a plant the fluid washed away (sugar cane above its lowest cane) breaks too.
    let broken = break_hanging(ctx, world_id, washed_away, false);
    wake_around(ctx, world_id, &broken);
    Ok(())
}

/// Wakes the fluid at and beside a changed cell, each after its own fluid's step: what feeds them, or what they
/// feed, changed. `woken` keeps one run from waking a cell twice.
fn wake_changed(ctx: &ReducerContext, world_id: u32, grid: &Grid, at: [i64; 3], woken: &mut HashSet<[i64; 3]>) {
    for offset in AROUND {
        let near = [at[0] + offset[0], at[1] + offset[1], at[2] + offset[2]];
        let Some(cell) = grid.fluid_at(near) else { continue };
        if woken.insert(near) {
            wake(ctx, world_id, near, Duration::from_millis(u64::from(RULES.fluid(cell.fluid).step_ms)));
        }
    }
}

/// Wakes every fluid cell at or beside `cells` (where a player changed blocks), to step at once.
pub(in crate::world) fn wake_around(ctx: &ReducerContext, world_id: u32, cells: &[[i64; 3]]) {
    let palette = FluidPalette::new(ctx, &RULES);
    let Ok(world_type) = world_type_of(ctx, world_id) else { return };
    let grid = Grid::new(ctx, world_id, world_type, &RULES, &palette);
    let mut woken = HashSet::new();
    for at in cells {
        for offset in AROUND {
            let near = [at[0] + offset[0], at[1] + offset[1], at[2] + offset[2]];
            if grid.fluid_at(near).is_some() && woken.insert(near) {
                wake(ctx, world_id, near, Duration::ZERO);
            }
        }
    }
}
