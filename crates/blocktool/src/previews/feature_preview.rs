//! Feature previews: a tree, rock, bush or pool from `definitions/features/`
//! as the generator draws it, standing on a small plate of ground, one voxel
//! per block in the block's average color. Three sizes side by side, each
//! rolled from another seed, seen from above at an angle.

use std::collections::HashMap;
use std::path::Path;

use content::{Content, Facing, Rgb};
use picture::Voxels;
use worldgen::generate::{AIR, Palette, Part, sample_feature};

use super::write_voxel_views;

/// The seeds of the three samples.
const SAMPLES: [u64; 3] = [1, 2, 3];
/// The ground plate: grass on dirt, this many blocks past the feature's reach.
const GRASS: Rgb = [86, 132, 62];
const DIRT: Rgb = [110, 84, 58];
const PLATE_MARGIN: i64 = 2;
const PLATE_DEPTH: i32 = 4;
const VIEW: [f32; 3] = [-1.0, -0.8, -0.7];

/// Blocks in a box, as colors.
struct Scene {
    low: [i64; 3],
    size: [usize; 3],
    colors: HashMap<(i64, i64, i64), Rgb>,
}

impl Voxels for Scene {
    fn size(&self) -> [usize; 3] {
        self.size
    }

    fn color_at(&self, x: usize, y: usize, z: usize) -> Option<Rgb> {
        let at = (self.low[0] + x as i64, self.low[1] + y as i64, self.low[2] + z as i64);
        self.colors.get(&at).copied()
    }
}

pub fn write_feature_png(content: &Content, id: &str, path: &Path) -> Result<(), String> {
    let variants: Vec<String> = content.variants().map(|variant| variant.id.as_str().to_string()).collect();
    let palette = Palette::new(variants.iter().enumerate().map(|(index, id)| (id.clone(), index as u16 + 1)).collect::<Vec<_>>());
    let mut scenes = Vec::new();
    for seed in SAMPLES {
        let blocks = sample_feature(content, &palette, id, seed)?;
        scenes.push(scene(content, &variants, &blocks));
    }
    write_voxel_views(&scenes, VIEW, path)
}

/// The feature's blocks over the ground plate, in the generator's order:
/// carved blocks (pools) over anything, soft ones (leaves) only into air, then
/// solid ones over anything.
fn scene(content: &Content, variants: &[String], blocks: &[(i64, i32, i64, u16, Part, Facing)]) -> Scene {
    let reach = blocks.iter().map(|&(x, _, z, _, _, _)| x.abs().max(z.abs())).max().unwrap_or(0) + PLATE_MARGIN;
    let mut colors = ground_plate(reach);
    let mut average = HashMap::new();
    for pass in Part::ORDER {
        for &(x, y, z, block, part, _) in blocks.iter().filter(|block| block.4 == pass) {
            let at = (x, i64::from(y), z);
            if !part.writes_over(if colors.contains_key(&at) { 1 } else { AIR }) {
                continue;
            }
            if block == AIR {
                colors.remove(&at);
            } else {
                colors.insert(at, *average.entry(block).or_insert_with(|| average_color(content, &variants[usize::from(block) - 1])));
            }
        }
    }
    let low = [0, 1, 2].map(|axis| colors.keys().map(|key| [key.0, key.1, key.2][axis]).min().unwrap_or(0));
    let high = [0, 1, 2].map(|axis| colors.keys().map(|key| [key.0, key.1, key.2][axis]).max().unwrap_or(0));
    Scene { low, size: [0, 1, 2].map(|axis| (high[axis] - low[axis] + 1) as usize), colors }
}

/// Grass on dirt under the feature, `reach` blocks each way, its top at y = -1.
fn ground_plate(reach: i64) -> HashMap<(i64, i64, i64), Rgb> {
    let columns = (-reach..=reach).flat_map(|x| (-reach..=reach).map(move |z| (x, z)));
    columns.flat_map(|(x, z)| (-PLATE_DEPTH..0).map(move |y| ((x, i64::from(y), z), if y == -1 { GRASS } else { DIRT }))).collect()
}

/// The mean color of a variant's model voxels.
fn average_color(content: &Content, id: &str) -> Rgb {
    let model = content.variant(id).expect("palette made from the variants").model.bake();
    let [width, height, depth] = model.size();
    let (mut sum, mut count) = ([0u64; 3], 0u64);
    for (x, y, z) in (0..width).flat_map(|x| (0..height).flat_map(move |y| (0..depth).map(move |z| (x, y, z)))) {
        if let Some(color) = model.color_at(x, y, z) {
            (0..3).for_each(|channel| sum[channel] += u64::from(color[channel]));
            count += 1;
        }
    }
    sum.map(|channel| (channel / count.max(1)) as u8)
}
