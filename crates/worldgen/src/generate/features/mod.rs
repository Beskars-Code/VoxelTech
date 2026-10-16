//! Features on the ground: trees, boulders, spires, fallen logs, bushes, and
//! the rocks that show an ore vein below. Each biome layer is a grid of square
//! cells with at most one feature per cell, and every layer with the same
//! spacing shares one grid across biomes. A feature is decided from its cell's
//! seed and the ground at its spot, so any chunk can draw the features that
//! reach into it (Rule 4).
//!
//! A new kind of feature is one `Shape` variant in `content`, one `FeatureKind`
//! and one `Drawing` here, and one line in `FeatureEntry::new`.

mod shapes;
mod tree;

use content::{Content, ContentId, FeatureLayer, Shape};

use super::palette::Palette;
use super::random::{FEATURE, between, pick_weighted, roll};

/// Which part of a feature a block belongs to. Solid blocks (logs, rock) go in
/// over anything; soft ones (leaves) only fill air.
#[derive(Clone, Copy, PartialEq)]
pub enum Part {
    Solid,
    Soft,
}

/// Receives each block of a feature: world `x, y, z`, palette number, part.
pub type Put<'a> = dyn FnMut(i64, i32, i64, u16, Part) + 'a;

/// One kind of feature, with its blocks as palette numbers.
trait FeatureKind: Send + Sync {
    /// Rolls its size for one spot, standing on `base` (the block above the ground).
    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32) -> Box<dyn Drawing>;
}

/// One feature with its size rolled, ready to draw.
trait Drawing: Send + Sync {
    /// The highest y it reaches.
    fn top(&self) -> i32;
    /// The block that shows it on a map.
    fn marker(&self) -> u16;
    /// Every block, around the spot `(x, z)`; `seed` drives its roughness.
    fn blocks(&self, seed: u64, x: i64, z: i64, put: &mut Put);
}

struct FeatureEntry {
    weight: u32,
    /// How far it can reach sideways from its spot, in blocks (from `content::Shape::reach`).
    reach: i64,
    kind: Box<dyn FeatureKind>,
}

/// A biome's features on one grid.
pub struct LayerKind {
    spacing: i64,
    chance: f64,
    entries: Vec<FeatureEntry>,
}

/// Where a feature may stand: the top block's y, and the biome's layers there.
pub struct Site<'a> {
    pub top: i32,
    pub layers: &'a [LayerKind],
}

/// The grids every biome's layers sit on, and how far features reach.
pub struct FeaturePlan {
    grids: Vec<Grid>,
}

/// One distinct layer spacing, with the widest reach of any feature on it.
#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
struct Grid {
    spacing: i64,
    reach: i64,
}

/// One feature at its spot.
pub struct PlacedFeature {
    pub x: i64,
    pub z: i64,
    seed: u64,
    drawing: Box<dyn Drawing>,
}

impl LayerKind {
    pub fn new(layer: &FeatureLayer, content: &Content, palette: &Palette) -> Result<Self, String> {
        let entries = layer.kinds.iter().map(|id| FeatureEntry::new(id, content, palette)).collect::<Result<_, _>>()?;
        Ok(Self { spacing: i64::from(layer.spacing), chance: f64::from(layer.chance), entries })
    }

    fn reach(&self) -> i64 {
        self.entries.iter().map(|entry| entry.reach).max().unwrap_or(0)
    }
}

impl FeatureEntry {
    fn new(id: &ContentId, content: &Content, palette: &Palette) -> Result<Self, String> {
        let feature = content.feature(id.as_str()).ok_or_else(|| format!("no feature '{id}'"))?;
        let kind: Box<dyn FeatureKind> = match &feature.shape {
            Shape::Tree(shape) => Box::new(tree::TreeKind::new(shape, palette)?),
            Shape::Boulder(shape) => Box::new(shapes::BoulderKind::new(shape, palette)?),
            Shape::Spire(shape) => Box::new(shapes::SpireKind::new(shape, palette)?),
            Shape::FallenLog(shape) => Box::new(shapes::FallenLogKind::new(shape, palette)?),
            Shape::Bush(shape) => Box::new(shapes::BushKind::new(shape, palette)?),
        };
        Ok(Self { weight: feature.weight, reach: i64::from(feature.shape.reach()), kind })
    }
}

impl FeaturePlan {
    /// One grid per distinct spacing across every biome's layers.
    pub fn new<'a>(layers: impl IntoIterator<Item = &'a LayerKind>) -> Self {
        let mut grids: Vec<Grid> = Vec::new();
        for layer in layers {
            match grids.iter_mut().find(|grid| grid.spacing == layer.spacing) {
                Some(grid) => grid.reach = grid.reach.max(layer.reach()),
                None => grids.push(Grid { spacing: layer.spacing, reach: layer.reach() }),
            }
        }
        grids.sort_unstable();
        Self { grids }
    }

    /// Every feature that can reach the square from `(x0, z0)` that is `width`
    /// blocks wide, always in the same order. `site` tells where features may stand.
    pub fn features_near<'a>(
        &self,
        seed: u64,
        height: i32,
        (x0, z0, width): (i64, i64, i64),
        site: impl Fn(i64, i64) -> Option<Site<'a>>,
    ) -> Vec<PlacedFeature> {
        let mut features = Vec::new();
        for &Grid { spacing, reach } in &self.grids {
            let cells = |from: i64| (from - reach).div_euclid(spacing)..=(from + width - 1 + reach).div_euclid(spacing);
            for cell_z in cells(z0) {
                for cell_x in cells(x0) {
                    features.extend(feature_in_cell(seed, height, spacing, (cell_x, cell_z), &site));
                }
            }
        }
        features
    }

    /// The tallest feature placed in the one cell holding `(x, z)` on each grid,
    /// as `(top y, marker block)`. A cheap summary for far-away views; it skips
    /// features from neighboring cells that reach over the point.
    pub fn representative<'a>(&self, seed: u64, height: i32, (x, z): (i64, i64), site: impl Fn(i64, i64) -> Option<Site<'a>>) -> Option<(i32, u16)> {
        self.grids
            .iter()
            .filter_map(|&Grid { spacing, .. }| feature_in_cell(seed, height, spacing, (x.div_euclid(spacing), z.div_euclid(spacing)), &site))
            .map(|feature| (feature.top(), feature.marker()))
            .max_by_key(|&(top, _)| top)
    }
}

fn feature_in_cell<'a>(
    seed: u64,
    height: i32,
    spacing: i64,
    (cell_x, cell_z): (i64, i64),
    site: &impl Fn(i64, i64) -> Option<Site<'a>>,
) -> Option<PlacedFeature> {
    // The spacing picks the stream, so grids of different spacings never line up.
    let roll_at = |index: i64| roll(seed, FEATURE + spacing as u64, cell_x, cell_z, index);
    let x = cell_x * spacing + (roll_at(0) * spacing as f64) as i64;
    let z = cell_z * spacing + (roll_at(1) * spacing as f64) as i64;
    let ground = site(x, z)?;
    let layer = ground.layers.iter().find(|layer| layer.spacing == spacing)?;
    if roll_at(2) >= layer.chance {
        return None;
    }
    let weights: Vec<u32> = layer.entries.iter().map(|entry| entry.weight).collect();
    let entry = &layer.entries[pick_weighted(&weights, roll_at(3))];
    let drawing = entry.kind.place(&|index| roll_at(10 + index), ground.top + 1);
    (drawing.top() < height).then_some(PlacedFeature { x, z, seed, drawing })
}

impl PlacedFeature {
    /// A rock of `blocks` with `accents` (ores) mixed in at `share`, standing on
    /// `base`, for a vein's outcrop.
    pub fn outcrop(seed: u64, (x, z, base): (i64, i64, i32), radius: f64, blocks: Vec<u16>, accents: Vec<u16>, share: f64) -> Self {
        Self { x, z, seed, drawing: Box::new(shapes::Boulder::new(base, radius, blocks, accents, share)) }
    }

    /// The block that shows the feature on a map (leaves for a tree).
    pub fn marker(&self) -> u16 {
        self.drawing.marker()
    }

    /// The highest y the feature reaches (a tree's crown top), for far-away silhouettes.
    pub fn top(&self) -> i32 {
        self.drawing.top()
    }

    /// Calls `put` for every block of the feature, with its world position.
    pub fn blocks(&self, mut put: impl FnMut(i64, i32, i64, u16, Part)) {
        self.drawing.blocks(self.seed, self.x, self.z, &mut put);
    }
}

/// A size from `[low, high]` with one roll.
fn size(roll: f64, range: [u32; 2]) -> i32 {
    between(roll, range) as i32
}
