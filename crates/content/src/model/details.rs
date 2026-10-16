//! Raised details on a block's faces: bumps, moss, pebbles, tufts. Each face
//! texel gets a height of 0 to `DETAIL_VOXELS` above the block's full-cube
//! base and a color. Details are drawn on top of the base, so blocks always
//! touch their neighbors. Each face's details are one seamless pattern
//! `DETAIL_PATTERN_BLOCKS` blocks wide, laid over the world by position: they
//! run on across neighboring blocks of the same kind, and the ground repeats
//! only every `DETAIL_PATTERN_BLOCKS` blocks instead of every block.

use std::collections::BTreeMap;

use serde::Deserialize;

use super::palette::{Palette, Rgb};
use super::space::{BLOCK_SIZE, Face, check_scale};
use crate::noise::tiling_noise;

/// Tallest detail, in voxels above the face.
pub const DETAIL_VOXELS: u8 = 8;
/// Blocks across one face's details pattern, on each axis.
pub const DETAIL_PATTERN_BLOCKS: usize = 4;

const SIDE: usize = BLOCK_SIZE[0];
/// Texels across one face's details pattern.
const PATTERN: usize = SIDE * DETAIL_PATTERN_BLOCKS;

/// A block's `details` as written in its file.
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

fn all_faces() -> Vec<Face> {
    Face::ALL.to_vec()
}

/// A checked `details` section, ready to bake.
#[derive(Clone)]
pub struct DetailsDefinition {
    palette: Palette,
    steps: Vec<DetailStep>,
}

/// One face texel's detail: how many voxels it rises, and its color (0 for
/// the base's own color under it, else a palette value).
#[derive(Clone, Copy, Default)]
struct DetailTexel {
    height: u8,
    color: u8,
}

/// Baked details: a pattern of texels for each face.
pub struct Details {
    faces: [Vec<DetailTexel>; 6],
    colors: Vec<Rgb>,
}

impl DetailsFile {
    /// Checks the section and its steps.
    pub(crate) fn check(&self) -> Result<DetailsDefinition, String> {
        let palette = Palette::empty().with(&self.colors)?;
        if self.steps.is_empty() {
            return Err("'details' needs at least one step".to_string());
        }
        for (index, step) in self.steps.iter().enumerate() {
            step.check(&palette).map_err(|message| format!("details step {} ({}): {message}", index + 1, step.kind()))?;
        }
        Ok(DetailsDefinition { palette, steps: self.steps.clone() })
    }
}

impl DetailStep {
    fn kind(&self) -> &'static str {
        match self {
            DetailStep::Bumps(_) => "bumps",
            DetailStep::Patches(_) => "patches",
        }
    }

    fn check(&self, palette: &Palette) -> Result<(), String> {
        let (colors, heights, faces, scale) = match self {
            DetailStep::Bumps(step) => (&step.colors, [1, step.height], &step.faces, step.scale),
            DetailStep::Patches(step) => {
                if step.colors.is_empty() {
                    return Err("'colors' must list at least one color".to_string());
                }
                if !(step.amount > 0.0 && step.amount <= 1.0) {
                    return Err(format!("'amount' must be above 0 and at most 1, found {}", step.amount));
                }
                (&step.colors, step.height, &step.faces, step.scale)
            }
        };
        for color in colors {
            palette.check(color)?;
        }
        if !(1 <= heights[0] && heights[0] <= heights[1] && heights[1] <= DETAIL_VOXELS) {
            return Err(format!("'height' must be from 1 to {DETAIL_VOXELS} voxels (low before high)"));
        }
        if faces.is_empty() {
            return Err("'faces' must list at least one face, or be left out for all six".to_string());
        }
        check_scale(scale)
    }

    fn apply(&self, texels: &mut [Vec<DetailTexel>; 6], palette: &Palette) {
        match self {
            DetailStep::Bumps(step) => {
                let colors: Vec<u8> = step.colors.iter().map(|color| palette.voxel(color)).collect();
                for &face in &step.faces {
                    raise(&mut texels[face as usize], step.seed ^ face.salt(), step.scale, |noise| {
                        let height = ((noise * f32::from(step.height + 1)) as u8).min(step.height);
                        (height, pick(&colors, noise))
                    });
                }
            }
            DetailStep::Patches(step) => {
                let colors: Vec<u8> = step.colors.iter().map(|color| palette.voxel(color)).collect();
                let threshold = 1.0 - step.amount;
                let [low, high] = step.height;
                for &face in &step.faces {
                    raise(&mut texels[face as usize], step.seed ^ face.salt(), step.scale, |noise| {
                        if noise < threshold {
                            return (0, 0);
                        }
                        let share = (noise - threshold) / step.amount;
                        let height = (low + (share * f32::from(high - low + 1)) as u8).min(high);
                        (height, pick(&colors, share))
                    });
                }
            }
        }
    }
}

/// Raises each texel of one face's pattern to what `shape` gives for its
/// tiling noise, where that is taller than what is there (a later step wins a tie).
fn raise(texels: &mut [DetailTexel], seed: u32, scale: f32, shape: impl Fn(f32) -> (u8, u8)) {
    let cells = (SIDE as f32 / scale).round().max(1.0);
    let period = cells as i32 * DETAIL_PATTERN_BLOCKS as i32;
    for v in 0..PATTERN {
        for u in 0..PATTERN {
            let point = [u as f32 * cells / SIDE as f32, v as f32 * cells / SIDE as f32, 0.0];
            let (height, color) = shape(tiling_noise(seed, point, period));
            let texel = &mut texels[u + PATTERN * v];
            if height > 0 && height >= texel.height {
                *texel = DetailTexel { height, color };
            }
        }
    }
}

/// A color from the list by a value in `[0, 1)`; 0 (the base's color) for an empty list.
fn pick(colors: &[u8], value: f32) -> u8 {
    if colors.is_empty() {
        return 0;
    }
    colors[((value * colors.len() as f32) as usize).min(colors.len() - 1)]
}

impl DetailsDefinition {
    pub fn bake(&self) -> Details {
        let mut faces: [Vec<DetailTexel>; 6] = std::array::from_fn(|_| vec![DetailTexel::default(); PATTERN * PATTERN]);
        for step in &self.steps {
            step.apply(&mut faces, &self.palette);
        }
        Details { faces, colors: self.palette.colors() }
    }
}

impl Details {
    /// The detail above the outermost voxel `voxel` on the face looking along
    /// `axis` (0 x, 1 y, 2 z), toward positive or negative: its height in
    /// voxels (0 for none) and its color (`None` for the base's own color).
    /// Across the face, `voxel` counts from the pattern's corner and may reach
    /// into the next blocks of the pattern; the pattern repeats past its end.
    pub fn at(&self, axis: usize, positive: bool, voxel: [usize; 3]) -> (u8, Option<Rgb>) {
        let face = match (axis, positive) {
            (0, true) => Face::East,
            (0, false) => Face::West,
            (1, true) => Face::Top,
            (1, false) => Face::Bottom,
            (2, true) => Face::South,
            _ => Face::North,
        };
        let (u, v) = face.across(voxel);
        let texel = self.faces[face as usize][u as usize % PATTERN + PATTERN * (v as usize % PATTERN)];
        let color = texel.color.checked_sub(1).map(|index| self.colors[usize::from(index)]);
        (texel.height, color)
    }
}
