//! Items: anything that sits in a slot of a container. A new item is one
//! file in `definitions/items/`; every placeable block variant is also an
//! item. What a slot accepts and how items move is decided by the server
//! (`spacetimedb/src/items/`).

mod item_type;
mod stacking;

pub(crate) use item_type::{block_item, check_fluid_containers, parse_item};
pub use item_type::{HeldFluid, ItemType};
pub(crate) use stacking::StackFile;
pub use stacking::{FULL_STACK, LARGEST_STACK, Stacking, slot_limit};
