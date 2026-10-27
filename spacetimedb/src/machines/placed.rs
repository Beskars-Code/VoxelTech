//! Placed blocks that open something come and go with their block: placing one makes its entity and its slots;
//! removing it spills what its slots hold onto the ground, keeping each stack's wear, and forgets everything it had.
//! A new map forgets a world's without spilling.

use content::{Opens, Variant};
use spacetimedb::{ReducerContext, Table};

use super::{BlockContainer, BlockEntity, SlotRole, block_container, block_entity, machine, power, work};
use crate::definitions::content;
use crate::items::{ItemStack, add_block_container, remove_container};
use crate::world::center_of;
use crate::world_items;

/// After a block was placed at `at` in a world: one that opens something gets its entity, storage its container,
/// and a machine its input, power and output containers and an idle `machine` row.
pub fn block_placed(ctx: &ReducerContext, world_id: u32, at: [i64; 3], variant: &Variant) {
    let Some(opens) = &variant.opens else { return };
    let [x, y, z] = at;
    let entity = ctx.db.block_entity().insert(BlockEntity { id: 0, world_id, x, y, z, block: variant.id.as_str().to_string() }).id;
    match opens {
        Opens::Workbench => {}
        Opens::Storage(slots) => add_slots(ctx, entity, SlotRole::Storage, *slots),
        Opens::Machine(id) => add_machine(ctx, entity, content().machine(id.as_str()).expect("blocks name machines, checked at load")),
    }
}

fn add_machine(ctx: &ReducerContext, entity: u64, machine: &content::Machine) {
    add_slots(ctx, entity, SlotRole::Input, machine.inputs);
    for (role, slots) in power::slots(machine.power) {
        add_slots(ctx, entity, role, slots);
    }
    add_slots(ctx, entity, SlotRole::Output, machine.outputs);
    ctx.db.machine().insert(work::idle(entity));
}

fn add_slots(ctx: &ReducerContext, entity: u64, role: SlotRole, slots: u32) {
    let container = add_block_container(ctx, slots).id;
    ctx.db.block_container().insert(BlockContainer { container, entity, role });
}

/// After the block placed at `at` in a world was removed: what its slots held falls from where it stood, and its
/// entity goes with everything it had.
pub fn block_removed(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) {
    let [x, y, z] = at;
    let Some(entity) = ctx.db.block_entity().by_position().filter((world_id, x, y, z)).next() else { return };
    for stack in forget(ctx, entity.id) {
        world_items::spawn(ctx, world_id, center_of(at), &stack.item, stack.count, stack.wear, None);
    }
}

/// Forgets every placed block of a world as its map is replaced, with what they held.
pub fn remove_all_in(ctx: &ReducerContext, world_id: u32) {
    let ids: Vec<u64> = ctx.db.block_entity().by_position().filter(world_id).map(|entity| entity.id).collect();
    for id in ids {
        forget(ctx, id);
    }
}

/// Removes an entity with its containers, its machine row and timers; gives the stacks its containers held.
fn forget(ctx: &ReducerContext, entity: u64) -> Vec<ItemStack> {
    let containers: Vec<u64> = ctx.db.block_container().entity().filter(entity).map(|row| row.container).collect();
    ctx.db.block_container().entity().delete(entity);
    work::forget(ctx, entity);
    ctx.db.block_entity().id().delete(entity);
    containers.into_iter().flat_map(|container| remove_container(ctx, container)).collect()
}
