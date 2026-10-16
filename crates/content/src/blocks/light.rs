//! Light a block gives off, such as a torch's: how far it reaches, its color,
//! and which of the model's colors glow. The light level uses Minecraft's
//! scale, so per-block light can later spread from the same number.

use serde::Deserialize;

use crate::model::{Palette, Rgb, parse_hex};

/// The brightest light level, which reaches this many blocks.
const BRIGHTEST_LIGHT: u8 = 15;

/// A block's `light` as written in its file.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct LightFile {
    level: u8,
    color: String,
    #[serde(default)]
    glow: Vec<String>,
    #[serde(default)]
    flicker: f32,
}

/// Checked light: its level (1 to 15, how many blocks it reaches), its color,
/// and the model colors that glow (a voxel glows when its color is one of them).
#[derive(Clone)]
pub struct BlockLight {
    pub level: u8,
    pub color: Rgb,
    pub glow: Vec<Rgb>,
    /// How much it flickers, like a flame: 0 (steady) to 1 (dips to dark).
    pub flicker: f32,
}

impl LightFile {
    /// Checks the light against the block's shared model colors. Only blocks
    /// drawn from their voxels (`can_glow`: solid blocks and plants) may glow.
    pub(crate) fn check(&self, palette: &Palette, can_glow: bool) -> Result<BlockLight, String> {
        if !self.glow.is_empty() && !can_glow {
            return Err("'light': only solid blocks and plants can 'glow'".to_string());
        }
        if !(1..=BRIGHTEST_LIGHT).contains(&self.level) {
            return Err(format!("'light': 'level' must be from 1 to {BRIGHTEST_LIGHT}, found {}", self.level));
        }
        if !(0.0..=1.0).contains(&self.flicker) {
            return Err(format!("'light': 'flicker' must be from 0 to 1, found {}", self.flicker));
        }
        let color = parse_hex(&self.color).ok_or_else(|| format!("'light': 'color' '{}' is not a '#rrggbb' color", self.color))?;
        let glow = self
            .glow
            .iter()
            .map(|name| palette.rgb(name).ok_or_else(|| format!("'light': 'glow' names '{name}', which is not one of the shared model's colors")))
            .collect::<Result<_, _>>()?;
        Ok(BlockLight { level: self.level, color, glow, flicker: self.flicker })
    }
}
