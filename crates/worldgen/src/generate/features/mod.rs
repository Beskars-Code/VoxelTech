//! Features on the ground: trees, boulders, spires, fallen logs, bushes,
//! pools, and the rocks that show an ore vein below. Each biome layer is a grid of square
//! cells with at most one feature per cell, and every layer with the same
//! spacing shares one grid across biomes. A feature is decided from its cell's
//! seed and the ground at its spot, so any chunk can draw the features that
//! reach into it (Rule 4). Where features of two grids would meet, the one on
//! the narrower grid gives way (`room`).
//!
//! A new kind of feature is one `Shape` variant in `content`, one `FeatureKind`
//! and one `Drawing` here, and one line in `FeatureEntry::new`.

mod pool;
mod room;
mod shapes;
mod tree;

use content::{Content, Facing, FeatureLayer, Shape};

use super::AIR;
use super::palette::Palette;
use super::random::{FEATURE, between, pick_weighted, roll};

/// Which part of a feature a block belongs to. Carved blocks (a pool's water,
/// rim and the air cleared above it) go in first, over anything; soft ones
/// (leaves) then only fill air; solid ones (logs, rock) go in last, over anything.
#[derive(Clone, Copy, PartialEq)]
pub enum Part {
    Carve,
    Solid,
    Soft,
}

impl Part {
    /// The order the parts go in, so the same features give the same blocks everywhere.
    pub const ORDER: [Part; 3] = [Part::Carve, Part::Soft, Part::Solid];

    /// Whether a block of this part replaces what is already at its spot (`slot`).
    pub fn writes_over(self, slot: u16) -> bool {
        match self {
            Part::Carve | Part::Solid => true,
            Part::Soft => slot == AIR,
        }
    }
}

/// Receives each block of a feature: world `x, y, z`, palette number, part, facing.
pub type Put<'a> = dyn FnMut(i64, i32, i64, u16, Part, Facing) -> Option<()> + 'a;

/// One kind of feature, with its blocks as palette numbers.
trait FeatureKind: Send + Sync {
    /// Rolls its size for one spot, standing on `base` (the block above the ground).
    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32, work: &super::QueryWork<'_>) -> Option<Box<dyn Drawing>>;

    /// The steepest ground (height change per block) it may stand on.
    fn steepest(&self) -> f64 {
        f64::INFINITY
    }

    /// Whether it must stay inside its own grid cell, so two of them never meet (pools).
    fn keeps_to_its_cell(&self) -> bool {
        false
    }
}

/// One feature with its size rolled, ready to draw.
trait Drawing: Send + Sync {
    /// The highest y it reaches.
    fn top(&self) -> i32;
    /// The block that shows it on a map.
    fn marker(&self) -> u16;
    /// Every block, around the spot `(x, z)`; `seed` drives its roughness.
    fn blocks(&self, seed: u64, x: i64, z: i64, work: &super::QueryWork<'_>, put: &mut Put) -> Option<()>;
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
#[derive(Clone, Copy)]
pub struct Site<'a> {
    pub top: i32,
    /// Height change per block across the spot.
    pub slope: f64,
    pub layers: &'a [LayerKind],
}

/// The grids every biome's layers sit on, and how far features reach.
pub struct FeaturePlan {
    grids: Vec<Grid>,
}

/// One distinct layer spacing, with the widest reach of any feature on it and the highest chance any biome gives it.
#[derive(Clone, Copy)]
struct Grid {
    spacing: i64,
    reach: i64,
    most_chance: f64,
}

/// One feature at its spot.
pub struct PlacedFeature {
    pub x: i64,
    pub z: i64,
    /// How far it can reach sideways from its spot, in blocks.
    reach: i64,
    seed: u64,
    drawing: Box<dyn Drawing>,
}

impl LayerKind {
    pub fn new(layer: &FeatureLayer, content: &Content, palette: &Palette) -> Result<Self, String> {
        let entries = layer.kinds.iter().map(|id| FeatureEntry::new(id.as_str(), content, palette)).collect::<Result<_, _>>()?;
        Ok(Self { spacing: i64::from(layer.spacing), chance: f64::from(layer.chance), entries })
    }

    fn reach(&self) -> i64 {
        self.entries.iter().map(|entry| entry.reach).max().unwrap_or(0)
    }
}

impl FeatureEntry {
    fn new(id: &str, content: &Content, palette: &Palette) -> Result<Self, String> {
        let feature = content.feature(id).ok_or_else(|| format!("no feature '{id}'"))?;
        let kind: Box<dyn FeatureKind> = match &feature.shape {
            Shape::Tree(shape) => Box::new(tree::TreeKind::new(shape, palette, content)?),
            Shape::Boulder(shape) => Box::new(shapes::BoulderKind::new(shape, palette)?),
            Shape::Spire(shape) => Box::new(shapes::SpireKind::new(shape, palette)?),
            Shape::FallenLog(shape) => Box::new(shapes::FallenLogKind::new(shape, palette, content)?),
            Shape::Bush(shape) => Box::new(shapes::BushKind::new(shape, palette)?),
            Shape::Pool(shape) => Box::new(pool::PoolKind::new(shape, palette)?),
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
                Some(grid) => {
                    grid.reach = grid.reach.max(layer.reach());
                    grid.most_chance = grid.most_chance.max(layer.chance);
                }
                None => grids.push(Grid { spacing: layer.spacing, reach: layer.reach(), most_chance: layer.chance }),
            }
        }
        grids.sort_unstable_by_key(|grid| (grid.spacing, grid.reach));
        Self { grids }
    }

    /// Every feature that can reach the square from `(x0, z0)` that is `width`
    /// blocks wide, always in the same order, but those that give way to one on a
    /// wider grid or to a `standing` one. `site` tells where features may stand.
    pub fn try_features_near<'a>(&self, seed: u64, height: i32, (x0, z0, width): (i64, i64, i64), standing: &[PlacedFeature], site: impl Fn(i64, i64) -> Option<Site<'a>>, work: &super::QueryWork<'_>) -> Option<Vec<PlacedFeature>> {
        let mut rivals = room::Rivals::new(standing, work)?;
        let mut features = Vec::new();
        for (index, &Grid { spacing, reach, .. }) in self.grids.iter().enumerate() {
            let cells = |from: i64| (from - reach).div_euclid(spacing)..=(from + width - 1 + reach).div_euclid(spacing);
            for cell_z in cells(z0) {
                for cell_x in cells(x0) {
                    work.step()?;
                    let Some(feature) = try_feature_in_cell(seed, height, spacing, (cell_x, cell_z), &site, work)? else { continue };
                    if !rivals.crowd(&feature, &self.grids[index + 1..], (seed, height), &site, work)? {
                        work.push(&mut features, feature)?;
                    }
                }
            }
        }
        Some(features)
    }

    /// Every feature that reaches the square from `(x0, z0)` that is `width` blocks wide, each standing where `site`
    /// says, none giving way to another. Far terrain's coarse cells use it, with the cell's one column of ground for
    /// every spot, or with each spot's own ground, and it needs no neighbor columns.
    pub fn try_features_reaching<'a>(&self, seed: u64, height: i32, (x0, z0, width): (i64, i64, i64), site: impl Fn(i64, i64) -> Option<Site<'a>>, work: &super::QueryWork<'_>) -> Option<Vec<PlacedFeature>> {
        let mut features = Vec::new();
        for &grid in &self.grids {
            try_grid_reaching(seed, height, grid, (x0, z0, width), &site, work, &mut features)?;
        }
        Some(features)
    }

    /// How far around a square features from it can meet a standing one: a
    /// feature reaching into it stands at most a cell and its reach outside, and
    /// reaches as far again.
    pub fn meeting_reach(&self) -> i64 {
        self.grids.iter().map(|grid| grid.spacing + 2 * grid.reach).max().unwrap_or(0)
    }
}

/// Adds to `features` every feature of one grid that reaches the square from `(x0, z0)` that is `width` blocks wide.
fn try_grid_reaching<'a>(seed: u64, height: i32, grid: Grid, (x0, z0, width): (i64, i64, i64), site: &impl Fn(i64, i64) -> Option<Site<'a>>, work: &super::QueryWork<'_>, features: &mut Vec<PlacedFeature>) -> Option<()> {
    let Grid { spacing, reach, .. } = grid;
    let cells = |from: i64| (from - reach).div_euclid(spacing)..=(from + width - 1 + reach).div_euclid(spacing);
    for cell_z in cells(z0) {
        for cell_x in cells(x0) {
            let found = try_feature_reaching(seed, height, grid, (cell_x, cell_z), (x0, z0, width), site, work)?;
            if let Some(feature) = found { work.push(features, feature)?; }
        }
    }
    Some(())
}

/// The feature of a grid cell when it reaches the square from `(x0, z0)` that is `width` blocks wide.
fn try_feature_reaching<'a>(seed: u64, height: i32, grid: Grid, cell: (i64, i64), (x0, z0, width): (i64, i64, i64), site: &impl Fn(i64, i64) -> Option<Site<'a>>, work: &super::QueryWork<'_>) -> Option<Option<PlacedFeature>> {
    // A roll no biome's chance passes holds nothing, wherever the cell lies: skip reading its ground.
    if chance_roll(seed, grid.spacing, cell) >= grid.most_chance { return Some(None); }
    let found = try_feature_in_cell(seed, height, grid.spacing, cell, site, work)?;
    Some(found.filter(|feature| feature.reaches((x0, z0), width)))
}

/// The roll `try_feature_in_cell` compares with its layer's chance.
fn chance_roll(seed: u64, spacing: i64, (cell_x, cell_z): (i64, i64)) -> f64 {
    roll(seed, FEATURE + spacing as u64, cell_x, cell_z, 2)
}

fn try_feature_in_cell<'a>(seed: u64, height: i32, spacing: i64, (cell_x, cell_z): (i64, i64), site: &impl Fn(i64, i64) -> Option<Site<'a>>, work: &super::QueryWork<'_>) -> Option<Option<PlacedFeature>> {
    work.step()?;
    // The spacing picks the stream, so grids of different spacings never line up.
    let roll_at = |index: i64| roll(seed, FEATURE + spacing as u64, cell_x, cell_z, index);
    let x = cell_x * spacing + (roll_at(0) * spacing as f64) as i64;
    let z = cell_z * spacing + (roll_at(1) * spacing as f64) as i64;
    let Some(ground) = site(x, z) else { return Some(None); };
    let Some(layer) = ground.layers.iter().find(|layer| layer.spacing == spacing) else { return Some(None); };
    if chance_roll(seed, spacing, (cell_x, cell_z)) >= layer.chance {
        return Some(None);
    }
    let entry = weighted_entry(layer, roll_at(3), work)?;
    if !may_stand(entry, &ground, (x, z), (cell_x, cell_z), spacing) { return Some(None); }
    let drawing = entry.kind.place(&|index| roll_at(10 + index), ground.top + 1, work)?;
    Some((drawing.top() < height).then_some(PlacedFeature { x, z, reach: entry.reach, seed, drawing }))
}

fn weighted_entry<'a>(layer: &'a LayerKind, roll: f64, work: &super::QueryWork<'_>) -> Option<&'a FeatureEntry> {
    let mut weights = work.capacity(layer.entries.len())?;
    for entry in &layer.entries { work.step()?; weights.push(entry.weight); }
    Some(&layer.entries[pick_weighted(&weights, roll)])
}

fn may_stand(entry: &FeatureEntry, ground: &Site<'_>, position: (i64, i64), cell: (i64, i64), spacing: i64) -> bool {
    if ground.slope > entry.kind.steepest() { return false; }
    !entry.kind.keeps_to_its_cell() || inside_cell(position, cell, spacing, entry.reach)
}

impl PlacedFeature {
    /// A rock of `blocks` with `accents` (ores) mixed in at `share`, standing on
    /// `base`, for a vein's outcrop.
    pub fn outcrop(seed: u64, (x, z, base): (i64, i64, i32), radius: f64, blocks: Vec<u16>, accents: Vec<u16>, share: f64) -> Self {
        Self::try_outcrop(seed, (x, z, base), radius, blocks, accents, share, &super::QueryWork::unlimited()).expect("unlimited outcrop")
    }

    pub(super) fn try_outcrop(seed: u64, (x, z, base): (i64, i64, i32), radius: f64, blocks: Vec<u16>, accents: Vec<u16>, share: f64, work: &super::QueryWork<'_>) -> Option<Self> {
        let reach = radius.ceil() as i64 + 2;
        Some(Self { x, z, reach, seed, drawing: work.boxed(shapes::Boulder::new(base, radius, blocks, accents, share))? })
    }

    /// Whether any of its blocks can fall in the square from `(x0, z0)` that is `width` blocks wide.
    pub fn reaches(&self, (x0, z0): (i64, i64), width: i64) -> bool {
        self.x + self.reach >= x0 && self.x - self.reach < x0 + width && self.z + self.reach >= z0 && self.z - self.reach < z0 + width
    }

    /// The block that shows the feature on a map (leaves for a tree).
    pub fn marker(&self) -> u16 {
        self.drawing.marker()
    }

    /// Calls `put` for every block of the feature, with its world position.
    pub fn blocks(&self, mut put: impl FnMut(i64, i32, i64, u16, Part, Facing)) {
        self.try_blocks(&super::QueryWork::unlimited(), |x, y, z, number, part, facing| { put(x, y, z, number, part, facing); Some(()) }).expect("unlimited feature drawing");
    }

    pub fn try_blocks(&self, work: &super::QueryWork<'_>, mut put: impl FnMut(i64, i32, i64, u16, Part, Facing) -> Option<()>) -> Option<()> {
        self.drawing.blocks(self.seed, self.x, self.z, work, &mut put)
    }
}

/// Every block of one feature standing on flat ground whose top is at y = -1,
/// at `(0, 0)`, sized by rolls from `seed`, in drawing order: for previews.
pub fn sample_feature(content: &Content, palette: &Palette, id: &str, seed: u64) -> Result<Vec<(i64, i32, i64, u16, Part, Facing)>, String> {
    let entry = FeatureEntry::new(id, content, palette)?;
    let work = super::QueryWork::unlimited();
    let drawing = entry.kind.place(&|index| roll(seed, FEATURE, 0, 0, index), 0, &work).expect("unlimited sample placement");
    let mut blocks = Vec::new();
    drawing.blocks(seed, 0, 0, &work, &mut |x, y, z, block, part, facing| { blocks.push((x, y, z, block, part, facing)); Some(()) }).expect("unlimited sample drawing");
    Ok(blocks)
}

/// Whether everything within `reach` of the spot lies inside its cell.
fn inside_cell((x, z): (i64, i64), (cell_x, cell_z): (i64, i64), spacing: i64, reach: i64) -> bool {
    let inside = |at: i64, cell: i64| at - reach >= cell * spacing && at + reach < (cell + 1) * spacing;
    inside(x, cell_x) && inside(z, cell_z)
}

/// A size from `[low, high]` with one roll.
fn size(roll: f64, range: [u32; 2]) -> i32 {
    between(roll, range) as i32
}
