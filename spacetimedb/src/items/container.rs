//! Containers and the item stacks in their slots. Every item in the game sits
//! in exactly one slot of one container.

use spacetimedb::{Identity, ReducerContext, SpacetimeType, Table};

use crate::definitions::content;

/// Slots in a player's backpack.
pub const BACKPACK_SLOTS: u32 = 27;

/// Slots in a player's hotbar: what their hand can hold (keys 1 to 9).
pub const HOTBAR_SLOTS: u32 = 9;

/// Slots in a player's crafting grid: 3 by 3, row by row from the top left.
pub const CRAFTING_GRID_SLOTS: u32 = content::GRID_CELLS as u32;

/// What a container is, which decides what its slots accept and where a
/// quick move sends an item. A placed block's containers (a chest's, a
/// furnace's) are Backpacks whose slots also follow their `machines::SlotRole`.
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

/// A player's container, or a placed block's (a chest, a furnace: owned by the database itself, see
/// `machines::BlockContainer`).
#[spacetimedb::table(accessor = container, public)]
#[derive(Clone)]
pub struct Container {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub owner: Identity,
    pub kind: ContainerKind,
    /// Slots are numbered from 0 to `size - 1`.
    pub size: u32,
    /// How many items a full stack holds in its slots (`content::slot_limit`): `content::FULL_STACK` for a player's.
    #[default(content::FULL_STACK)]
    pub stack_limit: u32,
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
    /// From 1 to what one slot of its container holds (`Container::slot_limit`).
    pub count: u32,
    /// How many uses of a tool's durability are spent; 0 for anything else. Stacks of one item merge only at the
    /// same wear.
    #[default(0)]
    pub wear: u32,
}

impl Container {
    /// How many of an item one of its slots holds: the item's stacking with this container's full stack. Every
    /// stack size check on the server goes through here. `None` for an item no longer in the definitions.
    pub fn slot_limit(&self, item: &str) -> Option<u32> {
        content().item(item).map(|item| content::slot_limit(item.stacking, self.stack_limit))
    }

    /// Whether it holds a placed block's slots (owned by the database itself) rather than a player's.
    pub fn is_block_container(&self, ctx: &ReducerContext) -> bool {
        self.owner == ctx.database_identity()
    }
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

/// A new container for a placed block's slots (a chest's, a furnace's input): owned by the database itself, of kind
/// Backpack (what its slots take comes from `machines::SlotRole`), holding a player's full stack per slot.
pub fn add_block_container(ctx: &ReducerContext, size: u32) -> Container {
    let container = Container { id: 0, owner: ctx.database_identity(), kind: ContainerKind::Backpack, size, stack_limit: content::FULL_STACK };
    ctx.db.container().insert(container)
}

/// Removes a container and its stacks; gives the stacks it held.
pub fn remove_container(ctx: &ReducerContext, id: u64) -> Vec<ItemStack> {
    let stacks = stacks_in(ctx, id);
    ctx.db.item_stack().container().delete(id);
    ctx.db.container().id().delete(id);
    stacks
}

/// Any container, a player's or a placed block's.
pub fn find_container(ctx: &ReducerContext, id: u64) -> Option<Container> {
    ctx.db.container().id().find(id)
}

/// The stacks in a container, by slot.
pub fn stacks_in(ctx: &ReducerContext, container: u64) -> Vec<ItemStack> {
    let mut stacks: Vec<ItemStack> = ctx.db.item_stack().container().filter(container).collect();
    stacks.sort_by_key(|stack| stack.slot);
    stacks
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
