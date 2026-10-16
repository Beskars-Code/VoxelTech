//! What dresses a biome's ground besides its surface and soil: patches of
//! other blocks on top (stone through grass, snow on gravel), and level bands
//! of rock near the surface and on cliffs (mesas, canyon walls). Both are pure
//! functions of seed and position (Rule 4).

use content::{Strata, SurfacePatch};

use super::noise::{fractal_2d, noise_level};
use super::palette::Palette;

/// Noise streams for surface patches; each patch adds its place in the list.
const PATCHES: u64 = 700;

pub struct PatchKind {
    pub block: u16,
    /// Whether the biome's plants grow on it.
    pub plants: bool,
    /// Patches cover the ground where the noise rises above this.
    threshold: f64,
    size: f64,
}

pub struct StrataKind {
    bands: Vec<u16>,
    band_height: i32,
    pub depth: i32,
}

impl PatchKind {
    pub fn new(patch: &SurfacePatch, palette: &Palette) -> Result<Self, String> {
        Ok(Self { block: palette.number(&patch.block)?, plants: patch.plants, threshold: noise_level(f64::from(patch.amount)), size: f64::from(patch.size) })
    }
}

impl StrataKind {
    pub fn new(strata: &Strata, palette: &Palette) -> Result<Self, String> {
        let bands = strata.bands.iter().map(|band| palette.number(band)).collect::<Result<_, _>>()?;
        Ok(Self { bands, band_height: strata.band_height as i32, depth: strata.depth as i32 })
    }

    /// The band at height `y`.
    pub fn band(&self, y: i32) -> u16 {
        self.bands[y.div_euclid(self.band_height).rem_euclid(self.bands.len() as i32) as usize]
    }
}

/// The first patch covering `(x, z)`, if any.
pub fn patch_at(seed: u64, patches: &[PatchKind], x: f64, z: f64) -> Option<&PatchKind> {
    patches.iter().enumerate().find_map(|(index, patch)| {
        let noise = fractal_2d(seed, PATCHES + index as u64 * 4, x / patch.size, z / patch.size, 3);
        (noise > patch.threshold).then_some(patch)
    })
}
