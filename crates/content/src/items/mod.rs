//! Items: anything that sits in a slot of a container. A new item is one
//! file in `definitions/items/`; every placeable block variant is also an
//! item. What a slot accepts and how items move is decided by the server
//! (`spacetimedb/src/items/`).

mod item_type;

pub(crate) use item_type::{block_item, parse_item};
pub use item_type::{BLOCK_STACK, ItemType, LARGEST_STACK};
