use serde::Deserialize;

use crate::model::palette::Palette;
use crate::model::space::{Face, Region, Size, check_scale};
use crate::model::voxel_model::VoxelModel;

/// Paints the solid voxels near one face with a layer of uneven depth, such
/// as grass over dirt. `depth` is `[thinnest, thickest]` in voxels.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct CoatStep {
    face: Face,
    color: String,
    depth: [u8; 2],
    scale: f32,
    seed: u32,
}

impl CoatStep {
    pub(crate) fn check(&self, palette: &Palette, size: Size) -> Result<(), String> {
        palette.check(&self.color)?;
        check_scale(self.scale)?;
        let [thinnest, thickest] = self.depth.map(usize::from);
        let deepest = size[self.face.axis()];
        if thinnest > thickest || thickest == 0 || thickest > deepest {
            return Err(format!(
                "'depth' must be [thinnest, thickest] with thinnest <= thickest and thickest from 1 to {deepest}, found {:?}",
                self.depth
            ));
        }
        Ok(())
    }

    pub(crate) fn apply(&self, model: &mut VoxelModel, palette: &Palette) {
        let value = palette.voxel(&self.color);
        let [thinnest, thickest] = self.depth.map(usize::from);
        let seed = self.seed ^ self.face.salt();
        let size = model.size();
        for voxel in Region::whole(size).voxels() {
            if !model.is_solid(voxel) {
                continue;
            }
            let (u, v) = self.face.across(voxel);
            let noise = model.noise(seed, [u, v, 0.0], self.scale);
            let thickness = thinnest + (noise * (thickest - thinnest + 1) as f32) as usize;
            if self.face.depth(voxel, size) < thickness {
                model.set(voxel, value);
            }
        }
    }
}
