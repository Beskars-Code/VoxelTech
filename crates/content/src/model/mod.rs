//! A voxel model (a block, or one part of a creature): named colors plus the
//! ordered steps that shape it, inside a box of a given size.
//! A new kind of step is one new file and one new `Step` variant.

mod details;
mod palette;
mod ray;
mod space;
mod steps;
mod voxel_model;

use serde::Deserialize;

use steps::{BoxStep, CoatStep, NoiseStep, PatternStep, ReliefStep, SpotsStep};

pub(crate) use details::DetailsFile;
pub use details::{DETAIL_PATTERN_BLOCKS, DETAIL_VOXELS, Details, DetailsDefinition};
pub(crate) use palette::Palette;
pub use palette::Rgb;
pub(crate) use palette::parse_hex;
pub(crate) use space::{BLOCK_SIZE, LARGEST_SIDE, Size};
pub use space::VOXELS_PER_SIDE;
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
    /// The largest declared relief depth, including inherited and variant steps.
    /// This is a conservative edge band: later steps may refill carved voxels.
    pub fn relief_depth(&self) -> u8 {
        self.steps.iter().filter_map(|step| match step {
            Step::Relief(relief) => Some(relief.depth()),
            _ => None,
        }).max().unwrap_or(0)
    }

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
