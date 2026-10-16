use serde::Deserialize;

use super::check::{check_range, check_variant, require};
use crate::Content;
use crate::content_id::ContentId;

/// Something placed on the ground by a biome: a tree, a boulder, a spire, a
/// fallen log, a bush or a pool. Biomes list features in layers (see `FeatureLayer`).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Feature {
    pub id: ContentId,
    pub name: String,
    /// How often this feature is picked compared with the others in the same layer.
    pub weight: u32,
    pub shape: Shape,
}

/// What a feature looks like. A new kind of formation is a new variant here
/// plus its drawing code in the generator.
#[derive(Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Shape {
    Tree(TreeShape),
    Boulder(BoulderShape),
    Spire(SpireShape),
    FallenLog(FallenLogShape),
    Bush(BushShape),
    Pool(PoolShape),
}

/// A trunk of one log variant under a crown of one leaves variant.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct TreeShape {
    pub log: String,
    pub leaves: String,
    /// `[shortest, tallest]` trunk in blocks.
    pub trunk_height: [u32; 2],
    /// Blocks across the trunk: 1 for most trees, 2 or 3 for giants.
    #[serde(default = "one")]
    pub trunk_width: u32,
    pub crown: Crown,
    /// `[smallest, largest]` distance from the trunk to the crown's edge, in blocks.
    pub crown_radius: [u32; 2],
}

/// The crown's shape. A new shape is a new variant here plus its drawing code.
#[derive(Clone, Copy, Deserialize, PartialEq)]
#[serde(rename_all = "lowercase")]
pub enum Crown {
    /// A ball around the top of the trunk (birch).
    Round,
    /// Rings that narrow toward the top (spruce).
    Cone,
    /// A cloud of overlapping balls around the upper trunk (oak, jungle).
    Blob,
    /// A flat, wide canopy on top (acacia).
    Umbrella,
    /// A ball with strands of leaves hanging down from its edge (willow).
    Droop,
    /// Long fronds arching out and down from the top of the trunk (palm).
    Palm,
    /// Bare trunk (dead trees).
    None,
}

/// A lumpy rock half sunk into the ground, made of a random mix of `blocks`.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct BoulderShape {
    pub blocks: Vec<String>,
    /// `[smallest, largest]` radius in blocks.
    pub radius: [u32; 2],
}

/// A tall pillar that narrows toward its tip: hoodoos, rock needles, ice spikes.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SpireShape {
    /// Horizontal bands from the bottom up, repeating; one entry for a single block.
    pub bands: Vec<String>,
    /// Blocks per band.
    #[serde(default = "one")]
    pub band_height: u32,
    /// `[shortest, tallest]` height above the ground.
    pub height: [u32; 2],
    /// `[thinnest, widest]` radius at the base.
    pub radius: [u32; 2],
}

/// A tree trunk lying on the ground.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct FallenLogShape {
    pub log: String,
    /// `[shortest, longest]` in blocks.
    pub length: [u32; 2],
}

/// A low, round clump of leaves.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct BushShape {
    pub leaves: String,
    /// `[smallest, largest]` radius in blocks.
    pub radius: [u32; 2],
}

/// A pool sunk into flat ground: water in a round bowl, ringed by rim blocks
/// (a hot spring's colored bands, an oasis's sand), with an optional block in
/// the middle of its bottom (a steam vent).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PoolShape {
    pub water: String,
    /// One-block rings around the water, from the inside out. The first also lines the bowl.
    pub rim: Vec<String>,
    #[serde(default)]
    pub center: Option<String>,
    /// `[smallest, largest]` radius of the water in blocks.
    pub radius: [u32; 2],
    /// `[shallowest, deepest]` water in the middle, in blocks.
    pub depth: [u32; 2],
}

/// Features reach at most this far from where they stand, which bounds how far
/// around itself a chunk must look for features.
const FEATURE_REACH: u32 = 24;

impl Shape {
    /// How far the feature can reach sideways from where it stands, in blocks.
    pub fn reach(&self) -> u32 {
        match self {
            // A palm's trunk leans a quarter of its crown radius, and its fronds have leaflets one block to the side.
            Shape::Tree(tree) if tree.crown == Crown::Palm => tree.crown_radius[1] + tree.crown_radius[1].div_ceil(4) + 1 + tree.trunk_width,
            Shape::Tree(tree) => tree.crown_radius[1] + tree.trunk_width,
            // A boulder's radius rolls up to half a block past its largest, and its lumpy edge reaches one more.
            Shape::Boulder(boulder) => boulder.radius[1] + 2,
            Shape::Spire(spire) => spire.radius[1] + 1,
            Shape::FallenLog(log) => log.length[1],
            Shape::Bush(bush) => bush.radius[1],
            Shape::Pool(pool) => pool.radius[1] + pool.rim.len() as u32 + 1,
        }
    }
}

fn one() -> u32 {
    1
}

pub(crate) fn parse_feature(text: &str, content: &Content) -> Result<Feature, String> {
    let feature: Feature = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!feature.name.trim().is_empty(), "'name' must not be empty")?;
    require(feature.weight > 0, "'weight' must be at least 1")?;
    match &feature.shape {
        Shape::Tree(tree) => check_tree(tree, content)?,
        Shape::Boulder(boulder) => check_blocks("boulder.blocks", &boulder.blocks, content).and(check_range("boulder.radius", boulder.radius, 1, 12))?,
        Shape::Spire(spire) => check_spire(spire, content)?,
        Shape::FallenLog(log) => check_variant(&log.log, content).and(check_range("fallen_log.length", log.length, 2, 16))?,
        Shape::Bush(bush) => check_variant(&bush.leaves, content).and(check_range("bush.radius", bush.radius, 1, 4))?,
        Shape::Pool(pool) => check_pool(pool, content)?,
    }
    require(feature.shape.reach() <= FEATURE_REACH, &format!("the feature reaches more than {FEATURE_REACH} blocks from where it stands"))?;
    Ok(feature)
}

fn check_tree(tree: &TreeShape, content: &Content) -> Result<(), String> {
    check_variant(&tree.log, content)?;
    check_variant(&tree.leaves, content)?;
    check_range("tree.trunk_height", tree.trunk_height, 2, 60)?;
    require((1..=3).contains(&tree.trunk_width), "'tree.trunk_width' must be from 1 to 3")?;
    check_range("tree.crown_radius", tree.crown_radius, 0, 14)
}

fn check_spire(spire: &SpireShape, content: &Content) -> Result<(), String> {
    check_blocks("spire.bands", &spire.bands, content)?;
    require(spire.band_height >= 1, "'spire.band_height' must be at least 1")?;
    check_range("spire.height", spire.height, 2, 60)?;
    check_range("spire.radius", spire.radius, 1, 10)
}

fn check_pool(pool: &PoolShape, content: &Content) -> Result<(), String> {
    check_variant(&pool.water, content)?;
    require((1..=4).contains(&pool.rim.len()), "'pool.rim' must list 1 to 4 rings")?;
    check_blocks("pool.rim", &pool.rim, content)?;
    if let Some(center) = &pool.center {
        check_variant(center, content)?;
    }
    check_range("pool.radius", pool.radius, 1, 12)?;
    check_range("pool.depth", pool.depth, 1, 8)
}

fn check_blocks(field: &str, blocks: &[String], content: &Content) -> Result<(), String> {
    require(!blocks.is_empty(), &format!("'{field}' must list at least one block"))?;
    blocks.iter().try_for_each(|block| check_variant(block, content))
}
