use serde::Deserialize;

use crate::model::palette::Palette;
use crate::model::space::Region;
use crate::model::voxel_model::VoxelModel;

/// Paints a repeating grid of colors over solid voxels: plaid, checks,
/// stripes or tiles. `rows` lists the grid from the bottom up; each row
/// runs around the model (along `x + z`), so the pattern wraps its sides.
/// Each grid cell is `size` voxels. With `only`, just voxels that currently
/// have one of those colors change.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct PatternStep {
    rows: Vec<Vec<String>>,
    size: u8,
    #[serde(default)]
    only: Vec<String>,
}

impl PatternStep {
    pub(crate) fn check(&self, palette: &Palette) -> Result<(), String> {
        let columns = self.rows.first().map_or(0, Vec::len);
        if columns == 0 || self.rows.iter().any(|row| row.len() != columns) {
            return Err("'rows' must list at least one row, all with the same number of colors (at least one)".to_string());
        }
        if self.size == 0 {
            return Err("'size' must be at least 1".to_string());
        }
        for color in self.rows.iter().flatten().chain(&self.only) {
            palette.check(color)?;
        }
        Ok(())
    }

    pub(crate) fn apply(&self, model: &mut VoxelModel, palette: &Palette) {
        let rows: Vec<Vec<u8>> = self.rows.iter().map(|row| row.iter().map(|color| palette.voxel(color)).collect()).collect();
        let only: Vec<u8> = self.only.iter().map(|color| palette.voxel(color)).collect();
        let size = usize::from(self.size);
        for voxel in Region::whole(model.size()).voxels() {
            if !model.can_repaint(voxel, &only) {
                continue;
            }
            let [x, y, z] = voxel;
            let row = &rows[(y / size) % rows.len()];
            model.set(voxel, row[((x + z) / size) % row.len()]);
        }
    }
}
