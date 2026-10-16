//! The colors a block shows, for particles that take the colors of the block
//! playing them (leaves falling, debris of a broken block).

use std::collections::HashMap;

use content::{Rgb, VoxelModel};

/// How many of a block's colors particles pick from.
const MOST_COLORS: usize = 6;

/// The block's most common voxel colors, most common first.
pub fn block_colors(model: &VoxelModel) -> Vec<Rgb> {
    let [width, height, depth] = model.size();
    let mut counts: HashMap<Rgb, usize> = HashMap::new();
    for z in 0..depth {
        for y in 0..height {
            for x in 0..width {
                if let Some(color) = model.color_at(x, y, z) {
                    *counts.entry(color).or_default() += 1;
                }
            }
        }
    }
    let mut colors: Vec<(Rgb, usize)> = counts.into_iter().collect();
    colors.sort_by(|a, b| b.1.cmp(&a.1).then(a.0.cmp(&b.0)));
    colors.into_iter().take(MOST_COLORS).map(|(color, _)| color).collect()
}
