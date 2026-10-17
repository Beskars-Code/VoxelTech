//! A creature standing still: its parts baked with a look and placed in one
//! box of voxels, trimmed to the voxels the look fills.

use content::{Content, EntityType, Look, Part, Rgb, VoxelModel};

use crate::Voxels;

pub struct Figure {
    size: [usize; 3],
    colors: Vec<Option<Rgb>>,
}

impl Figure {
    pub fn new(content: &Content, entity: &EntityType, look: &Look) -> Self {
        Self::with_parts(content, entity, look, |_| true)
    }

    /// Only the parts `keep` picks, such as the head for a player's chat icon.
    pub fn with_parts(content: &Content, entity: &EntityType, look: &Look, keep: impl Fn(&Part) -> bool) -> Self {
        Self::placed(entity, &content.bake_look(entity, look), keep)
    }

    /// The creature numbered `seed`, with its own colors where a wearable varies them.
    pub fn numbered(content: &Content, entity: &EntityType, look: &Look, seed: u32) -> Self {
        Self::placed(entity, &content.paint_creature(entity, look, Some(seed)).parts, |_| true)
    }

    fn placed(entity: &EntityType, models: &[VoxelModel], keep: impl Fn(&Part) -> bool) -> Self {
        let mut placed = Vec::new();
        // At rest a joint filler only repeats the voxels around its bend, so it is left out.
        let drawn = |part: &Part| part.fill.is_none() && keep(part);
        for (part, model) in entity.parts.iter().zip(models).filter(|(part, _)| drawn(part)) {
            let [width, height, depth] = part.size;
            let voxels = (0..depth).flat_map(|z| (0..height).flat_map(move |y| (0..width).map(move |x| [x, y, z])));
            for voxel in voxels {
                if let Some(color) = model.color_at(voxel[0], voxel[1], voxel[2]) {
                    placed.push(([0, 1, 2].map(|axis| part.at[axis] + voxel[axis] as i32), color));
                }
            }
        }
        let low = [0, 1, 2].map(|axis| placed.iter().map(|(cell, _)| cell[axis]).min().unwrap_or(0));
        let high = [0, 1, 2].map(|axis| placed.iter().map(|(cell, _)| cell[axis] + 1).max().unwrap_or(0));
        let size = [0, 1, 2].map(|axis| (high[axis] - low[axis]) as usize);
        let mut figure = Self { size, colors: vec![None; size.iter().product()] };
        for (cell, color) in placed {
            let index = figure.index([0, 1, 2].map(|axis| (cell[axis] - low[axis]) as usize));
            figure.colors[index] = Some(color);
        }
        figure
    }

    fn index(&self, [x, y, z]: [usize; 3]) -> usize {
        x + self.size[0] * (y + self.size[1] * z)
    }
}

impl Voxels for Figure {
    fn size(&self) -> [usize; 3] {
        self.size
    }

    fn color_at(&self, x: usize, y: usize, z: usize) -> Option<Rgb> {
        if x >= self.size[0] || y >= self.size[1] || z >= self.size[2] {
            return None;
        }
        self.colors[self.index([x, y, z])]
    }
}
