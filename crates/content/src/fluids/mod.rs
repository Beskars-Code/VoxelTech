//! Fluids (water, lava), from `definitions/fluids/*.json`: each is a world block with one variant per
//! state a cell of it can be in (a source, flowing 1 to 7, falling), plus how it flows. What happens
//! where two fluids meet is in `definitions/fluid_reactions/`. The server flows them (`crates/fluids`).

mod fluid;
mod fluid_file;
mod reaction;
mod presentation;

pub use fluid::{FLOWING_AMOUNTS, Fluid, FluidState};
pub use presentation::{FluidAppearance, FluidInteractions};
pub(crate) use fluid_file::read_fluid_file;
pub use reaction::FluidReaction;
pub(crate) use reaction::parse_reaction;
