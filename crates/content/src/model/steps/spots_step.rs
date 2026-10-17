use serde::Deserialize;

use crate::model::palette::Palette;
use crate::model::space::{Region, check_scale};
use crate::model::voxel_model::VoxelModel;

/// Paints scattered patches over solid voxels and leaves the rest as they
/// are: ore flecks, bark streaks, or holes with the color `empty`. `amount`
/// is roughly the share of voxels covered. With `only`, just voxels that
/// currently have one of those colors can change.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct SpotsStep {
    colors: Vec<String>,
    amount: f32,
    scale: f32,
    seed: u32,
    #[serde(default)]
    only: Vec<String>,
}

impl SpotsStep {
    pub(crate) fn check(&self, palette: &Palette) -> Result<(), String> {
        if self.colors.is_empty() {
            return Err("'colors' must list at least one color".to_string());
        }
        for color in self.colors.iter().chain(&self.only) {
            palette.check(color)?;
        }
        if !(self.amount > 0.0 && self.amount <= 1.0) {
            return Err(format!("'amount' must be above 0 and at most 1, found {}", self.amount));
        }
        check_scale(self.scale)
    }

    pub(crate) fn apply(&self, model: &mut VoxelModel, palette: &Palette) {
        let values: Vec<u8> = self.colors.iter().map(|color| palette.voxel(color)).collect();
        let only: Vec<u8> = self.only.iter().map(|color| palette.voxel(color)).collect();
        let threshold = 1.0 - self.amount;
        for voxel in Region::whole(model.size()).voxels() {
            if !model.can_repaint(voxel, &only) {
                continue;
            }
            let noise = model.noise(self.seed, voxel.map(|coordinate| coordinate as f32), self.scale);
            if noise >= threshold {
                let pick = (((noise - threshold) / self.amount) * values.len() as f32) as usize;
                model.set(voxel, values[pick.min(values.len() - 1)]);
            }
        }
    }
}
