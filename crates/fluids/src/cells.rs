//! The world as flowing sees it: each cell open, closed, or holding some fluid.

use content::FluidState;

use crate::rules::FluidKey;

/// What a cell holds, as far as fluids care.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Cell {
    /// Air, or a block flowing fluid washes away (grass, a flower).
    Open,
    /// Anything fluid never enters: a solid block, a torch, land not generated yet.
    Closed,
    Fluid(FluidCell),
}

/// A cell of fluid: which fluid, and how full.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct FluidCell {
    pub fluid: FluidKey,
    pub state: FluidState,
}

impl Cell {
    /// The cell's fluid state when it holds `fluid`.
    pub(crate) fn state_of(self, fluid: FluidKey) -> Option<FluidState> {
        match self {
            Cell::Fluid(cell) if cell.fluid == fluid => Some(cell.state),
            _ => None,
        }
    }
}

/// Reads cells by position (x east, y up, z south, in blocks).
pub trait Cells {
    fn cell(&self, at: [i64; 3]) -> Cell;
}
