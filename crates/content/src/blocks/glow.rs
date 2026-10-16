//! Model colors that shine by themselves without lighting anything around
//! them, such as an ore's flecks: no point light, only the color's own glow.

use serde::Deserialize;

use crate::model::{Palette, Rgb};

/// A block's or a variant's `glow` as written in its file.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct GlowFile {
    colors: Vec<String>,
    strength: f32,
}

/// A model color that glows `strength` (above 0, at most 1) as brightly as a
/// light's `glow` colors.
#[derive(Clone, Copy)]
pub struct Glow {
    pub color: Rgb,
    pub strength: f32,
}

impl GlowFile {
    /// Checks the glow against the model colors it may name.
    pub(crate) fn check(&self, palette: &Palette) -> Result<Vec<Glow>, String> {
        if self.colors.is_empty() {
            return Err("'glow': 'colors' must list at least one color".to_string());
        }
        if !(self.strength > 0.0 && self.strength <= 1.0) {
            return Err(format!("'glow': 'strength' must be above 0 and at most 1, found {}", self.strength));
        }
        self.colors
            .iter()
            .map(|name| {
                let color = palette.rgb(name).ok_or_else(|| format!("'glow': '{name}' is not one of the model's colors"))?;
                Ok(Glow { color, strength: self.strength })
            })
            .collect()
    }
}
