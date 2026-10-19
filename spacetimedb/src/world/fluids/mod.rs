//! Fluids in the world (water, lava). The server alone flows them: a change beside a fluid wakes it
//! (`queue.rs`), a timer steps the cells due (`crates/fluids` decides), and the changed sections are
//! stored edited (`grid.rs`). Buckets pour and take up sources (`bucket.rs`). Fluid generated with the
//! land stays still until something changes beside it.

mod bucket;
mod grid;
mod queue;

pub(super) use queue::wake_around;
