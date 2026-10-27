//! A particle's shape: a small voxel model in the block files' language
//! (`colors` and `steps`), whose voxels are as big as a block's voxels, so a
//! falling leaf or a chunk of debris matches the world around it.

use std::collections::BTreeMap;

use serde::Deserialize;

use crate::model::{ModelDefinition, Palette, Step};
use crate::world::check::require;

/// The longest side of a particle's shape, in voxels.
const LARGEST_SHAPE: usize = 15;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct ShapeFile {
    size: [usize; 3],
    #[serde(default)]
    colors: BTreeMap<String, String>,
    steps: Vec<Step>,
}

impl ShapeFile {
    pub(crate) fn check(&self) -> Result<ModelDefinition, String> {
        self.check_with(&BTreeMap::new())
    }

    /// The shape with `more_colors` added to its own (a form's model in a material's colors).
    pub(crate) fn check_with(&self, more_colors: &BTreeMap<String, String>) -> Result<ModelDefinition, String> {
        require(
            self.size.iter().all(|side| (1..=LARGEST_SHAPE).contains(side)),
            &format!("'size' must be from 1 to {LARGEST_SHAPE} voxels on each side"),
        )?;
        let palette = self.palette(more_colors)?;
        for (index, step) in self.steps.iter().enumerate() {
            step.check(&palette, self.size).map_err(|message| format!("step {} ({}): {message}", index + 1, step.kind()))?;
        }
        let shape = ModelDefinition { size: self.size, palette, steps: self.steps.clone(), tiling: false };
        let baked = shape.bake();
        let solid = (0..self.size[2]).any(|z| (0..self.size[1]).any(|y| (0..self.size[0]).any(|x| baked.color_at(x, y, z).is_some())));
        require(solid, "the shape has no voxels: its 'steps' must fill at least one")?;
        Ok(shape)
    }

    /// `more_colors`, then its own.
    fn palette(&self, more_colors: &BTreeMap<String, String>) -> Result<Palette, String> {
        Palette::empty().with(more_colors)?.with(&self.colors)
    }
}
