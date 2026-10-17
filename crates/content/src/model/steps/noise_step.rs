use serde::Deserialize;

use crate::model::palette::Palette;
use crate::model::space::{Region, Size, check_scale};
use crate::model::voxel_model::VoxelModel;

/// Recolors the solid voxels of a box (the whole block by default) with a
/// natural-looking mix of colors. With `only`, it recolors just the voxels
/// that currently have one of those colors.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct NoiseStep {
    colors: Vec<String>,
    scale: f32,
    seed: u32,
    #[serde(default)]
    from: Option<[u8; 3]>,
    #[serde(default)]
    to: Option<[u8; 3]>,
    #[serde(default)]
    only: Vec<String>,
}

impl NoiseStep {
    pub(crate) fn check(&self, palette: &Palette, size: Size) -> Result<(), String> {
        if self.colors.is_empty() {
            return Err("'colors' must list at least one color".to_string());
        }
        for color in self.colors.iter().chain(&self.only) {
            palette.check(color)?;
        }
        check_scale(self.scale)?;
        self.region(size).map(|_| ())
    }

    pub(crate) fn apply(&self, model: &mut VoxelModel, palette: &Palette) {
        let values: Vec<u8> = self.colors.iter().map(|color| palette.voxel(color)).collect();
        let only: Vec<u8> = self.only.iter().map(|color| palette.voxel(color)).collect();
        let region = self.region(model.size()).expect("region checked at load");
        for voxel in region.voxels() {
            if !model.can_repaint(voxel, &only) {
                continue;
            }
            let noise = model.noise(self.seed, voxel.map(|coordinate| coordinate as f32), self.scale);
            let pick = ((noise * values.len() as f32) as usize).min(values.len() - 1);
            model.set(voxel, values[pick]);
        }
    }

    fn region(&self, size: Size) -> Result<Region, String> {
        match (self.from, self.to) {
            (None, None) => Ok(Region::whole(size)),
            (Some(from), Some(to)) => Region::checked(from, to, size),
            _ => Err("give both 'from' and 'to', or neither".to_string()),
        }
    }
}
