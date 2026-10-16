//! A voxel model (a block, or one part of a creature): named colors plus the
//! ordered steps that shape it, inside a box of a given size.
//! A new kind of step is one new file and one new `Step` variant.

mod box_step;
mod coat_step;
mod details;
mod noise_step;
mod palette;
mod pattern_step;
mod ray;
mod relief_step;
mod space;
mod spots_step;
mod voxel_model;

use serde::Deserialize;

use box_step::BoxStep;
use coat_step::CoatStep;
pub(crate) use details::DetailsFile;
pub use details::{DETAIL_PATTERN_BLOCKS, DETAIL_VOXELS, Details, DetailsDefinition};
use noise_step::NoiseStep;
pub(crate) use palette::Palette;
use pattern_step::PatternStep;
pub use palette::Rgb;
pub(crate) use palette::parse_hex;
use relief_step::ReliefStep;
pub(crate) use space::{BLOCK_SIZE, LARGEST_SIDE, Size};
pub use space::VOXELS_PER_SIDE;
use spots_step::SpotsStep;
pub use voxel_model::VoxelModel;

/// A checked model, ready to bake.
#[derive(Clone)]
pub struct ModelDefinition {
    pub(crate) size: Size,
    pub(crate) palette: Palette,
    pub(crate) steps: Vec<Step>,
    /// A block whose pattern repeats every side, so it runs on into its neighbors.
    pub(crate) tiling: bool,
}

impl ModelDefinition {
    /// Runs every step in order on an empty model of its size.
    pub fn bake(&self) -> VoxelModel {
        let mut model = VoxelModel::empty(self.size, self.palette.colors());
        if self.tiling {
            model = model.tiling();
        }
        for step in &self.steps {
            step.apply(&mut model, &self.palette);
        }
        model
    }
}

/// Bakes layers painted one over the other on an empty model of `size`, such
/// as a creature part's wearables in slot order. Each layer names only its
/// own colors, so two layers may both call a color `base`.
pub(crate) fn bake_layers(size: Size, layers: &[(&Palette, &[Step])]) -> VoxelModel {
    let colors = layers.iter().flat_map(|(palette, _)| palette.colors()).collect();
    let mut model = VoxelModel::empty(size, colors);
    let mut offset = 0;
    for (palette, steps) in layers {
        let shifted = palette.shifted(offset);
        for step in *steps {
            step.apply(&mut model, &shifted);
        }
        offset += palette.colors().len();
    }
    model
}

#[derive(Clone, Deserialize)]
#[serde(rename_all = "lowercase")]
pub(crate) enum Step {
    Box(BoxStep),
    Noise(NoiseStep),
    Coat(CoatStep),
    Relief(ReliefStep),
    Spots(SpotsStep),
    Pattern(PatternStep),
}

impl Step {
    pub(crate) fn kind(&self) -> &'static str {
        match self {
            Step::Box(_) => "box",
            Step::Noise(_) => "noise",
            Step::Coat(_) => "coat",
            Step::Relief(_) => "relief",
            Step::Spots(_) => "spots",
            Step::Pattern(_) => "pattern",
        }
    }

    pub(crate) fn check(&self, palette: &Palette, size: Size) -> Result<(), String> {
        match self {
            Step::Box(step) => step.check(palette, size),
            Step::Noise(step) => step.check(palette, size),
            Step::Coat(step) => step.check(palette, size),
            Step::Relief(step) => step.check(),
            Step::Spots(step) => step.check(palette),
            Step::Pattern(step) => step.check(palette),
        }
    }

    fn apply(&self, model: &mut VoxelModel, palette: &Palette) {
        match self {
            Step::Box(step) => step.apply(model, palette),
            Step::Noise(step) => step.apply(model, palette),
            Step::Coat(step) => step.apply(model, palette),
            Step::Relief(step) => step.apply(model),
            Step::Spots(step) => step.apply(model, palette),
            Step::Pattern(step) => step.apply(model, palette),
        }
    }
}
