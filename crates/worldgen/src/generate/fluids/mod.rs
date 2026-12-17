//! Fluid materials shared by terrain, rivers, landforms and column sampling.

use content::{Content, FluidState};

use super::{AIR, BlockRun, Palette};

#[derive(Clone, Copy, Debug)]
pub struct FluidColumn {
    /// Highest occupied block, inclusive.
    pub top: i32,
    /// Body material, including its source or falling state.
    pub body: u16,
    /// Surface material, which can be ice over water.
    pub surface: u16,
}

impl FluidColumn {
    pub fn block_at(&self, y: i32) -> u16 {
        if y > self.top { return AIR; }
        if y == self.top { self.surface } else { self.body }
    }

    pub(super) fn runs(&self, bottom: i32) -> [Option<BlockRun>; 2] {
        let body_top = if self.surface == self.body { self.top + 1 } else { self.top };
        let run = |bottom, top, number| BlockRun { bottom, top, number, part: 0, facing: content::Facing::Up };
        let body = (bottom < body_top).then(|| run(bottom, body_top, self.body));
        let cap = (self.surface != self.body).then(|| run(self.top, self.top + 1, self.surface));
        [body, cap]
    }
}

#[derive(Clone, Copy)]
pub(super) struct FluidMaterial {
    pub source: u16,
    pub falling: u16,
}

impl FluidMaterial {
    pub fn new(id: &str, content: &Content, palette: &Palette) -> Result<Self, String> {
        let block = content.block_of(id).ok_or_else(|| format!("no fluid '{id}'"))?;
        let number = |state| {
            let variant = block.fluid_variant(state).ok_or_else(|| format!("'{id}' is not a fluid"))?;
            palette.number(variant.id.as_str())
        };
        Ok(Self { source: number(FluidState::Source)?, falling: number(FluidState::Falling)? })
    }
}

/// A landform's fluid surface before the world's height cap and sea offset.
#[derive(Clone, Copy)]
pub(super) struct FluidSurface {
    pub level: f64,
    pub number: u16,
}

impl FluidSurface {
    pub fn column(&self, sea_level: i32, height: i32, ground: i32, frozen: Option<u16>) -> Option<FluidColumn> {
        let top = ((f64::from(sea_level) + self.level).round() as i32).min(height - 1);
        (top > ground).then_some(FluidColumn { top, body: self.number, surface: frozen.unwrap_or(self.number) })
    }

    pub fn higher(a: Option<Self>, b: Option<Self>) -> Option<Self> {
        match (a, b) {
            (Some(a), Some(b)) => Some(if a.level >= b.level { a } else { b }),
            (a, b) => a.or(b),
        }
    }
}
