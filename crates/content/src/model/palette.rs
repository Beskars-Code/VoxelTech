use std::collections::BTreeMap;

/// A color as red, green, blue.
pub type Rgb = [u8; 3];

/// The reserved color name that removes voxels instead of painting them.
const EMPTY: &str = "empty";

/// A model's named colors. Voxels store `offset + index + 1`, so 0 stays
/// empty. The offset is 0 except for a layer painted over earlier layers'
/// colors (see `bake_layers`).
#[derive(Clone)]
pub(crate) struct Palette {
    names: Vec<String>,
    colors: Vec<Rgb>,
    offset: usize,
}

impl Palette {
    pub(crate) fn empty() -> Self {
        Self { names: Vec::new(), colors: Vec::new(), offset: 0 }
    }

    /// This palette plus more named colors. A name may be defined only once
    /// across a model, its base and its variant.
    pub(crate) fn with(&self, colors: &BTreeMap<String, String>) -> Result<Self, String> {
        let mut palette = self.clone();
        for (name, hex) in colors {
            if name == EMPTY {
                return Err(format!("'{EMPTY}' is reserved for removing voxels, pick another color name"));
            }
            if palette.names.contains(name) {
                return Err(format!("color '{name}' is already defined by the shared model or its base"));
            }
            let rgb = parse_hex(hex).ok_or_else(|| format!("color '{name}': '{hex}' is not a '#rrggbb' color"))?;
            palette.names.push(name.clone());
            palette.colors.push(rgb);
        }
        if palette.names.len() > 255 {
            return Err(format!("a model can use at most 255 colors, found {}", palette.names.len()));
        }
        Ok(palette)
    }

    pub(crate) fn check(&self, name: &str) -> Result<(), String> {
        if name == EMPTY || self.names.iter().any(|known| known == name) {
            return Ok(());
        }
        Err(format!("unknown color '{name}', the model has: {EMPTY}, {}", self.names.join(", ")))
    }

    /// The voxel value for a color that `check` accepted (0 for `empty`).
    pub(crate) fn voxel(&self, name: &str) -> u8 {
        if name == EMPTY {
            return 0;
        }
        let index = self.names.iter().position(|known| known == name).expect("color checked at load");
        (self.offset + index + 1) as u8
    }

    /// The color a name stands for, or `None` when the palette has no such name.
    pub(crate) fn rgb(&self, name: &str) -> Option<Rgb> {
        self.names.iter().position(|known| known == name).map(|index| self.colors[index])
    }

    pub(crate) fn colors(&self) -> Vec<Rgb> {
        self.colors.clone()
    }

    /// The same palette with the colors of `names` changed by `change`.
    pub(crate) fn recolored(&self, names: &[String], change: impl Fn(Rgb) -> Rgb) -> Self {
        let mut palette = self.clone();
        for (name, color) in palette.names.iter().zip(&mut palette.colors) {
            if names.contains(name) {
                *color = change(*color);
            }
        }
        palette
    }

    /// The same colors, stored after `offset` colors of earlier layers.
    pub(crate) fn shifted(&self, offset: usize) -> Self {
        Self { offset, ..self.clone() }
    }
}

pub(crate) fn parse_hex(hex: &str) -> Option<Rgb> {
    let digits = hex.strip_prefix('#').filter(|digits| digits.len() == 6)?;
    let channel = |at: usize| u8::from_str_radix(digits.get(at..at + 2)?, 16).ok();
    Some([channel(0)?, channel(2)?, channel(4)?])
}
