//! A player's containers: created when they connect and are missing (a
//! new player, or a kind of container added since), with the player
//! entity's starting items worn when the equipment is new.

use spacetimedb::{Identity, ReducerContext, Table};

use super::container::{BACKPACK_SLOTS, CRAFTING_GRID_SLOTS, Container, ContainerKind, HOTBAR_SLOTS, ItemStack, container, item_stack};
use crate::definitions::content;

/// Gives a player each container they lack: a backpack, a hotbar, a
/// crafting grid, and equipment wearing the starting items. Safe to call on
/// every connect.
pub fn give_starting_containers(ctx: &ReducerContext, player: Identity) {
    let has = |kind: ContainerKind| ctx.db.container().owner().filter(player).any(|container| container.kind == kind);
    let plain = [(ContainerKind::Backpack, BACKPACK_SLOTS), (ContainerKind::Hotbar, HOTBAR_SLOTS), (ContainerKind::CraftingGrid, CRAFTING_GRID_SLOTS)];
    for (kind, size) in plain {
        if !has(kind) {
            ctx.db.container().insert(Container { id: 0, owner: player, kind, size, stack_limit: content::FULL_STACK });
        }
    }
    if has(ContainerKind::Equipment) {
        return;
    }
    let entity = content().player_entity();
    let equipment = ctx.db.container().insert(Container {
        id: 0,
        owner: player,
        kind: ContainerKind::Equipment,
        size: entity.equipment.slots.len() as u32,
        stack_limit: content::FULL_STACK,
    });
    for item in &entity.equipment.starting {
        let wearable = content().worn_wearable(item.as_str()).expect("starting items are worn items, checked at load");
        let slot = entity.equipment.slots.iter().position(|slot| slot == &wearable.slot).expect("checked at load");
        ctx.db.item_stack().insert(ItemStack { id: 0, container: equipment.id, slot: slot as u32, item: item.to_string(), count: 1, wear: 0 });
    }
    log::info!("{player} got equipment and {} starting items", entity.equipment.starting.len());
}
