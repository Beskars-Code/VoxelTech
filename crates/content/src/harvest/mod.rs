//! Harvesting: what a tool is, what a block needs before it drops anything (its
//! `harvest`), how long breaking it takes with what is held, and what breaking
//! gives (`drops`, which creatures use too). The server breaks blocks with these
//! rules; the game shows the same break time through the bridge.

mod breaking;
mod drop;
mod tool;

pub use breaking::{Harvest, break_time, harvests};
pub(crate) use drop::{DropFile, check_drop_items, check_drops};
pub use drop::ItemDrop;
pub use tool::Tool;
