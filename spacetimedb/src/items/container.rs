//! Containers and the item stacks in their slots. Every item in the game sits
//! in exactly one slot of one container.

use spacetimedb::{Identity, ReducerContext, SpacetimeType};

use crate::definitions::content;

/// Slots in a player's backpack.
pub const BACKPACK_SLOTS: u32 = 27;

/// Slots in a player's hotbar: what their hand can hold (keys 1 to 9).
pub const HOTBAR_SLOTS: u32 = 9;

/// Slots in a player's crafting grid: 3 by 3, row by row from the top left.
pub const CRAFTING_GRID_SLOTS: u32 = content::GRID_CELLS as u32;

/// What a container is, which decides what its slots accept and where a
/// quick move sends an item. A machine's input or output is a new kind here.
#[derive(SpacetimeType, Clone, Copy, PartialEq, Eq, Debug)]
pub enum ContainerKind {
    /// A player's general storage: any item fits.
    Backpack,
    /// What a player wears: slot N holds an item worn in the player entity's
    /// Nth equipment slot.
    Equipment,
    /// The items a player holds ready: the block they place comes from the selected slot.
    Hotbar,
    /// The 3x3 grid a player crafts in: what it holds decides the recipe
    /// (`crafting/`). Any item fits.
    CraftingGrid,
}

#[spacetimedb::table(accessor = container, public)]
pub struct Container {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub owner: Identity,
    pub kind: ContainerKind,
    /// Slots are numbered from 0 to `size - 1`.
    pub size: u32,
}

/// Some items of one type in one slot.
#[spacetimedb::table(accessor = item_stack, public)]
#[derive(Clone)]
pub struct ItemStack {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub container: u64,
    pub slot: u32,
    /// The item type's ID, such as `voxeltech:jeans`.
    pub item: String,
    /// From 1 to the item type's `stack`.
    pub count: u32,
}

impl ContainerKind {
    /// Whether this kind of container takes the item in that slot.
    pub fn accepts(self, slot: u32, item: &str) -> bool {
        let content = content();
        match self {
            ContainerKind::Backpack | ContainerKind::Hotbar | ContainerKind::CraftingGrid => content.item(item).is_some(),
            ContainerKind::Equipment => {
                let player = content.player_entity();
                let worn = content.worn_wearable(item).filter(|wearable| wearable.entity == player.id);
                worn.is_some_and(|wearable| player.equipment.slots.get(slot as usize) == Some(&wearable.slot))
            }
        }
    }
}

/// The caller's own container, or an error naming why it cannot be used.
pub fn owned_container(ctx: &ReducerContext, id: u64) -> Result<Container, String> {
    let container = ctx.db.container().id().find(id).ok_or_else(|| format!("there is no container {id}"))?;
    if container.owner != ctx.sender() {
        return Err(format!("container {id} is not yours"));
    }
    Ok(container)
}

/// The caller's container of a kind, such as their backpack.
pub fn own_container_of_kind(ctx: &ReducerContext, kind: ContainerKind) -> Result<Container, String> {
    container_of_kind(ctx, ctx.sender(), kind)
}

/// A player's container of a kind.
pub fn container_of_kind(ctx: &ReducerContext, owner: Identity, kind: ContainerKind) -> Result<Container, String> {
    ctx.db
        .container()
        .owner()
        .filter(owner)
        .find(|container| container.kind == kind)
        .ok_or_else(|| format!("you have no {kind:?} container"))
}

/// The stack in a slot, if any.
pub fn stack_at(ctx: &ReducerContext, container: u64, slot: u32) -> Option<ItemStack> {
    ctx.db.item_stack().container().filter(container).find(|stack| stack.slot == slot)
}
