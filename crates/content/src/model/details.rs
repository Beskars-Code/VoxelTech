//! Raised details on a block's faces: bumps, moss, pebbles, tufts. Each face
//! texel gets a height of 0 to `DETAIL_VOXELS` above the block's full-cube
//! base and a color. Details are drawn on top of the base, so blocks always
//! touch their neighbors. Each face's details are one seamless pattern
//! `DETAIL_PATTERN_BLOCKS` blocks wide, laid over the world by position: they
//! run on across neighboring blocks of the same kind, and the ground repeats
//! only every `DETAIL_PATTERN_BLOCKS` blocks instead of every block. A detail
//! with no color of its own shows the block's outermost voxel under it.

use std::collections::BTreeMap;

use serde::Deserialize;

use super::palette::{Palette, Rgb};
use super::space::{BLOCK_SIZE, Face, check_scale};
use super::voxel_model::VoxelModel;
use crate::noise::tiling_noise;

/// Tallest detail, in voxels above the face.
pub const DETAIL_VOXELS: u8 = 8;
/// Blocks across one face's details pattern, on each axis.
pub const DETAIL_PATTERN_BLOCKS: usize = 4;

const SIDE: usize = BLOCK_SIZE[0];
/// Texels across one face's details pattern.
const PATTERN: usize = SIDE * DETAIL_PATTERN_BLOCKS;

/// A block's or a variant's `details` as written in its file.
#[derive(Clone, Default, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct DetailsFile {
    #[serde(default)]
    colors: BTreeMap<String, String>,
    steps: Vec<DetailStep>,
}

#[derive(Clone, Deserialize)]
#[serde(rename_all = "lowercase")]
enum DetailStep {
    Bumps(BumpsStep),
    Patches(PatchesStep),
    Raise(RaiseStep),
}

/// Raises the chosen faces (all six by default) in soft bumps up to `height`
/// voxels, in the face's own color underneath, or in a mix of `colors`.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
struct BumpsStep {
    height: u8,
    scale: f32,
    seed: u32,
    #[serde(default = "all_faces")]
    faces: Vec<Face>,
    #[serde(default)]
    colors: Vec<String>,
}

/// Scattered raised patches of `colors` (moss, pebbles, grass tufts) on the
/// chosen faces, `height` `[low, high]` voxels tall, covering about `amount`.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
struct PatchesStep {
    colors: Vec<String>,
    height: [u8; 2],
    amount: f32,
    scale: f32,
    seed: u32,
    #[serde(default = "all_faces")]
    faces: Vec<Face>,
}

/// Raises the texels standing on the model's voxels of `colors` (an ore's
/// flecks) on the chosen faces, `height` `[low, high]` voxels tall, in the
/// color of the voxel under them. `colors` name the model's colors.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
struct RaiseStep {
    colors: Vec<String>,
    height: [u8; 2],
    scale: f32,
    seed: u32,
    #[serde(default = "all_faces")]
    faces: Vec<Face>,
}

fn all_faces() -> Vec<Face> {
    Face::ALL.to_vec()
}

/// A checked `details` section, ready to bake over its variant's model.
#[derive(Clone)]
pub struct DetailsDefinition {
    palette: Palette,
    /// The model colors `raise` steps may name: the block's shared colors, plus a variant's own.
    model: Palette,
    steps: Vec<DetailStep>,
}

/// One face texel's detail: how many voxels it rises, and its color (0 for
/// the model's own color under it, else a palette value).
#[derive(Clone, Copy, Default)]
struct DetailTexel {
    height: u8,
    color: u8,
}

/// Baked details: a pattern of texels for each face, over the model's outermost voxels.
pub struct Details {
    faces: [Vec<DetailTexel>; 6],
    colors: Vec<Rgb>,
    /// Each face's outermost model voxels, `SIDE` by `SIDE`, `u` fastest.
    outer: [Vec<Rgb>; 6],
}

/// Faces by the axis they look along (0 x, 1 y, 2 z): toward negative, then positive.
const FACES_ALONG: [[Face; 2]; 3] = [[Face::West, Face::East], [Face::Bottom, Face::Top], [Face::North, Face::South]];

impl DetailsFile {
    /// Checks the section against its own colors and the model's (which `raise`
    /// names). A variant's details go on top of its block's (`under`): their
    /// colors add to the block's, and their steps run after the block's.
    pub(crate) fn check(&self, under: Option<&DetailsDefinition>, model: &Palette) -> Result<DetailsDefinition, String> {
        let under_palette = under.map_or_else(Palette::empty, |under| under.palette.clone());
        let palette = under_palette.with(&self.colors).map_err(|message| format!("'details': {message}"))?;
        if self.steps.is_empty() {
            return Err("'details' needs at least one step".to_string());
        }
        for (index, step) in self.steps.iter().enumerate() {
            step.check(&palette, model).map_err(|message| format!("details step {} ({}): {message}", index + 1, step.kind()))?;
        }
        let steps = under.map_or(&[][..], |under| &under.steps).iter().chain(&self.steps).cloned().collect();
        Ok(DetailsDefinition { palette, model: model.clone(), steps })
    }
}

impl DetailStep {
    fn kind(&self) -> &'static str {
        match self {
            DetailStep::Bumps(_) => "bumps",
            DetailStep::Patches(_) => "patches",
            DetailStep::Raise(_) => "raise",
        }
    }

    fn check(&self, palette: &Palette, model: &Palette) -> Result<(), String> {
        let (heights, faces, scale) = match self {
            DetailStep::Bumps(step) => {
                step.colors.iter().try_for_each(|color| palette.check(color))?;
                ([1, step.height], &step.faces, step.scale)
            }
            DetailStep::Patches(step) => {
                step.check(palette)?;
                (step.height, &step.faces, step.scale)
            }
            DetailStep::Raise(step) => {
                check_colors(&step.colors, model).map_err(|message| format!("{message} ('raise' names the model's colors, not the details colors)"))?;
                (step.height, &step.faces, step.scale)
            }
        };
        check_shape(heights, faces, scale)
    }

    fn apply(&self, details: &mut Details, definition: &DetailsDefinition) {
        match self {
            DetailStep::Bumps(step) => step.apply(details, &definition.palette),
            DetailStep::Patches(step) => step.apply(details, &definition.palette),
            DetailStep::Raise(step) => step.apply(details, &definition.model),
        }
    }
}

impl BumpsStep {
    fn apply(&self, details: &mut Details, palette: &Palette) {
        let colors: Vec<u8> = self.colors.iter().map(|color| palette.voxel(color)).collect();
        for &face in &self.faces {
            raise_face(&mut details.faces[face as usize], self.seed ^ face.salt(), self.scale, |noise, _| {
                let height = ((noise * f32::from(self.height + 1)) as u8).min(self.height);
                (height, pick(&colors, noise))
            });
        }
    }
}

impl PatchesStep {
    fn check(&self, palette: &Palette) -> Result<(), String> {
        if !(self.amount > 0.0 && self.amount <= 1.0) {
            return Err(format!("'amount' must be above 0 and at most 1, found {}", self.amount));
        }
        check_colors(&self.colors, palette)
    }

    fn apply(&self, details: &mut Details, palette: &Palette) {
        let colors: Vec<u8> = self.colors.iter().map(|color| palette.voxel(color)).collect();
        let threshold = 1.0 - self.amount;
        let [low, high] = self.height;
        for &face in &self.faces {
            raise_face(&mut details.faces[face as usize], self.seed ^ face.salt(), self.scale, |noise, _| {
                if noise < threshold {
                    return (0, 0);
                }
                let share = (noise - threshold) / self.amount;
                let height = (low + (share * f32::from(high - low + 1)) as u8).min(high);
                (height, pick(&colors, share))
            });
        }
    }
}

impl RaiseStep {
    fn apply(&self, details: &mut Details, model: &Palette) {
        let colors: Vec<Rgb> = self.colors.iter().filter_map(|color| model.rgb(color)).collect();
        let [low, high] = self.height;
        for &face in &self.faces {
            let outer = &details.outer[face as usize];
            raise_face(&mut details.faces[face as usize], self.seed ^ face.salt(), self.scale, |noise, texel| {
                if !colors.contains(&under(outer, texel)) {
                    return (0, 0);
                }
                ((low + (noise * f32::from(high - low + 1)) as u8).min(high), 0)
            });
        }
    }
}

/// A step that paints or picks by color lists at least one, each a color of `palette`.
fn check_colors(colors: &[String], palette: &Palette) -> Result<(), String> {
    if colors.is_empty() {
        return Err("'colors' must list at least one color".to_string());
    }
    colors.iter().try_for_each(|color| palette.check(color))
}

/// What every step checks the same way: its heights, faces and noise scale.
fn check_shape(heights: [u8; 2], faces: &[Face], scale: f32) -> Result<(), String> {
    if !(1 <= heights[0] && heights[0] <= heights[1] && heights[1] <= DETAIL_VOXELS) {
        return Err(format!("'height' must be from 1 to {DETAIL_VOXELS} voxels (low before high)"));
    }
    if faces.is_empty() {
        return Err("'faces' must list at least one face, or be left out for all six".to_string());
    }
    check_scale(scale)
}

/// Raises each texel `(u, v)` of one face's pattern to what `shape` gives for
/// its tiling noise there, where that is taller than what is there (a later
/// step wins a tie).
fn raise_face(texels: &mut [DetailTexel], seed: u32, scale: f32, shape: impl Fn(f32, (usize, usize)) -> (u8, u8)) {
    let cells = (SIDE as f32 / scale).round().max(1.0);
    let period = cells as i32 * DETAIL_PATTERN_BLOCKS as i32;
    for v in 0..PATTERN {
        for u in 0..PATTERN {
            let point = [u as f32 * cells / SIDE as f32, v as f32 * cells / SIDE as f32, 0.0];
            let (height, color) = shape(tiling_noise(seed, point, period), (u, v));
            let texel = &mut texels[u + PATTERN * v];
            if height > 0 && height >= texel.height {
                *texel = DetailTexel { height, color };
            }
        }
    }
}

/// The model's outermost voxel under texel `(u, v)` of a face's pattern: the
/// pattern lays the block's own face over every block it spans.
fn under(outer: &[Rgb], (u, v): (usize, usize)) -> Rgb {
    outer[u % SIDE + SIDE * (v % SIDE)]
}

/// A face's outermost model voxels, `SIDE` by `SIDE`, `u` fastest. Only solid
/// blocks have details, and a solid block fills its whole cube.
fn outer_layer(model: &VoxelModel, face: Face) -> Vec<Rgb> {
    let voxels = (0..SIDE * SIDE).map(|at| face.outer_voxel((at % SIDE, at / SIDE), BLOCK_SIZE));
    voxels.map(|[x, y, z]| model.color_at(x, y, z).expect("a block with details fills its cube, checked at load")).collect()
}

/// A color from the list by a value in `[0, 1)`; 0 (the base's color) for an empty list.
fn pick(colors: &[u8], value: f32) -> u8 {
    if colors.is_empty() {
        return 0;
    }
    colors[((value * colors.len() as f32) as usize).min(colors.len() - 1)]
}

impl DetailsDefinition {
    /// Bakes the details over `model`, the variant's baked model: its outermost
    /// voxels show under details with no color of their own, and decide where
    /// `raise` steps go.
    pub fn bake(&self, model: &VoxelModel) -> Details {
        let mut details = Details {
            faces: std::array::from_fn(|_| vec![DetailTexel::default(); PATTERN * PATTERN]),
            colors: self.palette.colors(),
            outer: Face::ALL.map(|face| outer_layer(model, face)),
        };
        for step in &self.steps {
            step.apply(&mut details, self);
        }
        details
    }

    /// The color one of its own color names stands for, or `None` when it has no such name.
    pub(crate) fn color(&self, name: &str) -> Option<Rgb> {
        self.palette.rgb(name)
    }
}

impl Details {
    /// The detail above the outermost voxel `voxel` on the face looking along
    /// `axis` (0 x, 1 y, 2 z), toward positive or negative: its height in
    /// voxels (0 for none) and its color (the model's own color under it when
    /// the detail has none). Across the face, `voxel` counts from the
    /// pattern's corner and may reach into the next blocks of the pattern; the
    /// pattern repeats past its end.
    pub fn at(&self, axis: usize, positive: bool, voxel: [usize; 3]) -> (u8, Rgb) {
        let face = FACES_ALONG[axis][usize::from(positive)];
        let (u, v) = face.across(voxel);
        let texel_at = (u as usize % PATTERN, v as usize % PATTERN);
        let texel = self.faces[face as usize][texel_at.0 + PATTERN * texel_at.1];
        let color = match texel.color.checked_sub(1) {
            Some(index) => self.colors[usize::from(index)],
            None => under(&self.outer[face as usize], texel_at),
        };
        (texel.height, color)
    }
}
