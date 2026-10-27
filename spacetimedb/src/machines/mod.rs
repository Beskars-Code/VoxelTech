//! Placed blocks you open, from their block file's `opens`: a workbench, storage
//! (a chest) or a machine (a furnace, `definitions/machines/`). Each placed one
//! is a `block_entity` row, made and forgotten with its block (`placed.rs`);
//! its slots are containers listed in `block_container`, which anyone may use
//! while the block is within their reach (`access.rs`). A machine's `machine`
//! row shows its work, which `work.rs` runs on timers, powered as its
//! definition's `Power` says (`power.rs`). `world/edit.rs` calls `block_placed`
//! after a block is placed and `block_removed` after one is removed; the item
//! moves call `slots_changed`.

mod access;
mod placed;
mod power;
mod slots;
mod work;

pub use access::{at_workbench, check_block_container, role_of};
pub use placed::{block_placed, block_removed, remove_all_in};
pub use work::slots_changed;

use content::Opens;
use spacetimedb::{SpacetimeType, TimeDuration, Timestamp};

use crate::definitions::content;

/// A placed block you open: a workbench, a chest, a furnace.
#[spacetimedb::table(
    accessor = block_entity,
    public,
    index(accessor = by_position, btree(columns = [world_id, x, y, z]))
)]
pub struct BlockEntity {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    pub world_id: u32,
    /// The cell it was placed in, in blocks: x east, y up, z south.
    pub x: i64,
    pub y: i64,
    pub z: i64,
    /// The placed variant's ID, such as `voxeltech:furnace`.
    pub block: String,
}

impl BlockEntity {
    /// What it opens, from its variant's definition; `None` once the definitions no longer say.
    fn opens(&self) -> Option<&'static Opens> {
        content().variant(&self.block)?.opens.as_ref()
    }
}

/// Which block a container belongs to, and what its slots are for. A block's containers are ordinary `container`
/// rows owned by the database itself (`ctx.database_identity()`) with kind `Backpack`: a new `ContainerKind`
/// variant would change the type of an existing column, which automatic migration refuses. What their slots
/// accept comes from `role`, not from the container's kind.
#[spacetimedb::table(accessor = block_container, public)]
pub struct BlockContainer {
    #[primary_key]
    pub container: u64,
    #[index(btree)]
    pub entity: u64,
    pub role: SlotRole,
}

/// What a block container's slots are for.
#[derive(SpacetimeType, Clone, Copy, PartialEq, Eq, Debug)]
pub enum SlotRole {
    /// Anything, such as a chest's slots.
    Storage,
    /// What a machine works on.
    Input,
    /// What a machine burns.
    Fuel,
    /// What a machine made; players take from it and never put in.
    Output,
}

impl SlotRole {
    /// Whether a player may put the item in a slot of this role: anything in storage and input, only what burns in
    /// fuel, nothing in output. The machine itself fills output.
    pub fn takes_from_player(self, item: &str) -> bool {
        match self {
            SlotRole::Storage | SlotRole::Input => true,
            SlotRole::Fuel => content().item(item).is_some_and(|item| item.fuel.is_some()),
            SlotRole::Output => false,
        }
    }
}

/// A machine's current work, for progress bars (the game computes progress from the times, as crafting does).
#[spacetimedb::table(accessor = machine, public)]
#[derive(Clone, PartialEq)]
pub struct Machine {
    #[primary_key]
    pub entity: u64,
    /// The machine recipe it runs, such as `voxeltech:smelt_copper_ore`.
    pub recipe: String,
    pub started_at: Timestamp,
    pub done_at: Timestamp,
    /// When the fuel burning now was lit, and when it runs out.
    pub burn_started: Timestamp,
    pub burn_until: Timestamp,
}

/// Seconds from a definition (a recipe's, a fuel's) as a duration.
fn duration(seconds: f32) -> TimeDuration {
    TimeDuration::from_micros((f64::from(seconds) * 1_000_000.0).round() as i64)
}
