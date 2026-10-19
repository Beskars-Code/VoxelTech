//! How fluids flow, after Minecraft: a cell of fluid falls first, otherwise spreads sideways one
//! `drop` lower per cell, and a flowing cell no longer fed dries up. Water between two sources becomes
//! a source too (`renews`); where two fluids meet, a reaction turns one into a block (lava to stone).
//!
//! It reads the world only through [`Cells`] and changes nothing itself: [`step`] gives the changes
//! one cell makes, and the caller writes them and wakes the cells around each change, which step in
//! turn. Still fluid (a sea) is never stepped until something changes beside it.
//!
//! A new fluid or reaction is a definition file (`definitions/fluids/`, `definitions/fluid_reactions/`),
//! never code here.

mod cells;
mod rules;
mod step;

pub use cells::{Cell, Cells, FluidCell};
pub use rules::{FluidKey, Rules};
pub use step::{Becomes, Change, step};
