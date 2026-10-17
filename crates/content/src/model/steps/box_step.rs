use serde::Deserialize;

use crate::model::palette::Palette;
use crate::model::space::{Region, Size};
use crate::model::voxel_model::VoxelModel;

/// Fills a box of voxels with one color.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct BoxStep {
    from: [u8; 3],
    to: [u8; 3],
    color: String,
}

impl BoxStep {
    pub(crate) fn check(&self, palette: &Palette, size: Size) -> Result<(), String> {
        Region::checked(self.from, self.to, size)?;
        palette.check(&self.color)
    }

    pub(crate) fn apply(&self, model: &mut VoxelModel, palette: &Palette) {
        let value = palette.voxel(&self.color);
        let region = Region::checked(self.from, self.to, model.size()).expect("region checked at load");
        for voxel in region.voxels() {
            model.set(voxel, value);
        }
    }
}
