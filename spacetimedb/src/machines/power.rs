//! What drives a machine, from its definition's `Power`: the slots its power needs, whether it has power for a run
//! now (and what giving it takes), and when that power runs out. A fuel machine burns one fuel item at a time: one is
//! lit only when a run needs power, and once lit it burns down even if the run stops. A new kind of power (an anvil
//! the player hits, steam) is one more arm in each function here.

use content::Power;
use spacetimedb::{ReducerContext, Timestamp};

use super::slots::MachineSlots;
use super::{Machine, SlotRole, duration};
use crate::definitions::content;
use crate::items::{ItemStack, take_from};

/// The slots a machine's power needs besides its inputs and outputs: a fuel machine's fuel slots.
pub(super) fn slots(power: Power) -> Vec<(SlotRole, u32)> {
    match power {
        Power::Fuel(slots) => vec![(SlotRole::Fuel, slots)],
    }
}

/// The machine's row powered for a run now, or `None` when it has no power: a fuel machine while its fuel burns, or
/// lighting the first fuel item in its fuel slots (taking it).
pub(super) fn powered(ctx: &ReducerContext, machine: &MachineSlots, row: &Machine) -> Option<Machine> {
    match machine.power() {
        Power::Fuel(_) => burning(ctx, machine, row),
    }
}

/// When the power for the run in progress runs out: when the fuel burning now is spent.
pub(super) fn runs_out(row: &Machine, power: Power) -> Timestamp {
    match power {
        Power::Fuel(_) => row.burn_until,
    }
}

fn burning(ctx: &ReducerContext, machine: &MachineSlots, row: &Machine) -> Option<Machine> {
    if row.burn_until > ctx.timestamp {
        return Some(row.clone());
    }
    let (stack, seconds) = machine.stacks(ctx, SlotRole::Fuel).into_iter().find_map(|stack| fuel_of(&stack).map(|seconds| (stack, seconds)))?;
    take_from(ctx, stack, 1);
    Some(Machine { burn_started: ctx.timestamp, burn_until: ctx.timestamp + duration(seconds), ..row.clone() })
}

/// Seconds one item of a stack burns, when it is fuel.
fn fuel_of(stack: &ItemStack) -> Option<f32> {
    content().item(&stack.item)?.fuel
}
