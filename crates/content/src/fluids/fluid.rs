//! A fluid (water, lava): how it flows and how it is drawn. Its world block, with one variant per
//! state a cell of it can be in, is built from the same file.

/// How full a fluid cell is: a source (a full, still cell, such as the sea), a flowing cell with
/// `amount` 1 to `FLOWING_AMOUNTS` (the nearer its source, the fuller), or falling (fed from above, full).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum FluidState {
    Source,
    Flowing(u8),
    Falling,
}

/// How many amounts a flowing cell has: 7 is one step from a source, 1 the last before it runs out.
pub const FLOWING_AMOUNTS: u8 = 7;

/// A full cell's amount: a source, or falling.
const FULL_AMOUNT: u8 = FLOWING_AMOUNTS + 1;

impl FluidState {
    /// Every state, in the order a fluid block's variants list them: the source first.
    pub fn all() -> impl Iterator<Item = FluidState> {
        std::iter::once(Self::Source).chain((1..=FLOWING_AMOUNTS).map(Self::Flowing)).chain(std::iter::once(Self::Falling))
    }

    /// How much fluid the cell holds, from 1 to `FULL_AMOUNT`.
    pub fn amount(self) -> u8 {
        match self {
            Self::Flowing(amount) => amount,
            Self::Source | Self::Falling => FULL_AMOUNT,
        }
    }

    /// How high its surface stands in its cell, in blocks: full for a source and a falling cell.
    pub fn height(self) -> f32 {
        f32::from(self.amount()) / f32::from(FULL_AMOUNT)
    }

    /// Its variant's key in the fluid block, or `None` for the source, which is the block itself
    /// (`voxeltech:water`), so the seas generated before fluids flowed keep their meaning.
    pub(crate) fn variant_key(self) -> Option<String> {
        match self {
            Self::Source => None,
            Self::Flowing(amount) => Some(format!("level_{amount}")),
            Self::Falling => Some("falling".to_string()),
        }
    }
}

use super::{FluidAppearance, FluidInteractions};

/// How a fluid flows and how it is drawn.
#[derive(Clone, Debug)]
pub struct Fluid {
    /// How much a flowing cell holds less than the one feeding it: water 1 (it spreads 7 cells), lava 2 (3 cells).
    pub drop: u8,
    /// How long it waits before each step of flowing, in milliseconds.
    pub step_ms: u32,
    /// Whether a cell between two sources, over ground or more of it, becomes a source too (water, not lava).
    pub renews: bool,
    /// Drawn as a see-through surface with the water material (water), or as glowing or plain terrain faces (lava).
    pub see_through: bool,
    pub appearance: FluidAppearance,
    pub interactions: FluidInteractions,
}

impl Fluid {
    /// How many cells it spreads sideways from a source over flat ground.
    pub fn spread(&self) -> u8 {
        FLOWING_AMOUNTS / self.drop
    }
}
