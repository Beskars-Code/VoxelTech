use serde::Deserialize;

use super::check::{check_chance, check_lengths, check_range, check_variant, require};
use crate::Content;
use crate::content_id::ContentId;
use crate::model::{Rgb, parse_hex};
use crate::weather::{BiomeWeather, check_biome_weather};

/// A biome: what covers the ground in one kind of place, which plants grow on
/// it, and which features (trees, rocks, bushes) stand on it.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Biome {
    pub id: ContentId,
    pub name: String,
    /// Where the biome can appear. Land biomes are picked by climate.
    #[serde(default)]
    pub place: BiomePlace,
    /// The climate the biome fits best, each from 0 (cold, dry) to 1 (hot, wet).
    /// A place gets the biome whose climate is closest to its own.
    pub temperature: f32,
    pub humidity: f32,
    /// From 0 to 1: a third climate map that makes biomes of a similar
    /// temperature and humidity take turns, in patches. 0.5 is the middle.
    #[serde(default = "middle")]
    pub variety: f32,
    /// The landform (world `landforms`) the biome belongs to. It then appears
    /// only where that landform stands, and wins there over the biomes of the
    /// same place without one (an atoll's lagoon is an ocean biome, its islands a shore one).
    #[serde(default)]
    pub landform: Option<ContentId>,
    /// Variant on top of the ground.
    pub surface: String,
    /// Other variants on top of the ground in patches, tried in order.
    #[serde(default)]
    pub surface_patches: Vec<SurfacePatch>,
    /// Variant under the surface, down to `soil_depth`.
    pub soil: String,
    /// `[thinnest, thickest]` soil in blocks, surface included.
    pub soil_depth: [u32; 2],
    /// Level bands of rock instead of plain stone near the surface and on cliffs (mesas, canyon walls).
    #[serde(default)]
    pub strata: Option<Strata>,
    /// Only ground at least this many blocks above sea level gets the biome (snowy peaks).
    #[serde(default)]
    pub above: u32,
    /// Variant that replaces the top layer of water, such as ice on a frozen ocean. Ocean
    /// biomes only: every place under water (sea, lake or river) takes an ocean biome.
    #[serde(default)]
    pub frozen_water: Option<String>,
    #[serde(default)]
    pub features: Vec<FeatureLayer>,
    /// Plants on single blocks (grass, flowers, bamboo), tried in order; the first that grows wins.
    #[serde(default)]
    pub ground_cover: Vec<GroundCover>,
    /// The biome's color on worldview maps, as `#rrggbb`.
    pub map_color: String,
    /// How windy and how wet the biome's places are compared with the world's average.
    #[serde(default)]
    pub weather: BiomeWeather,
}

/// Where a biome can appear.
#[derive(Clone, Copy, Default, Deserialize, PartialEq)]
#[serde(rename_all = "lowercase")]
pub enum BiomePlace {
    /// Above the shoreline, chosen by climate.
    #[default]
    Land,
    /// The strip of ground just above and below sea level.
    Shore,
    /// Under the sea.
    Ocean,
}

/// Patches of another variant on top of the ground (stone showing through grass, snow on gravel).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SurfacePatch {
    pub block: String,
    /// From 0 (none) to 1 (nearly all the ground).
    pub amount: f32,
    /// Rough width of a patch, in blocks.
    pub size: f32,
    /// Whether the biome's plants grow on it too (grass patches in a bog); bare by default.
    #[serde(default)]
    pub plants: bool,
}

/// Level bands of rock, repeating up the world, that replace plain stone
/// from the surface down to `depth` and on bare cliffs.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Strata {
    /// Variants from the bottom band up; the list repeats.
    pub bands: Vec<String>,
    /// Blocks per band.
    pub band_height: u32,
    /// How far below the ground the bands reach, in blocks.
    pub depth: u32,
}

/// One plant a biome grows on single blocks.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct GroundCover {
    /// Plant variants from the bottom up. A stack taller than the list repeats the
    /// second to last entry, so `["bamboo/stalk", "bamboo/top"]` grows any height.
    pub plant: Vec<String>,
    /// Share of places it grows on, from 0 to 1.
    pub chance: f32,
    /// `[shortest, tallest]` stack in blocks.
    #[serde(default = "single")]
    pub height: [u32; 2],
    /// From 0 (evenly scattered) to 1 (in patches with bare ground between).
    #[serde(default)]
    pub clumps: f32,
    #[serde(default)]
    pub on: CoverPlace,
    /// Only above this ore vein, so the plant hints at what lies below.
    #[serde(default)]
    pub vein: Option<ContentId>,
}

/// What a ground-cover plant grows on.
#[derive(Clone, Copy, Default, Deserialize, PartialEq)]
#[serde(rename_all = "lowercase")]
pub enum CoverPlace {
    /// The biome's dry ground.
    #[default]
    Ground,
    /// The surface of shallow inland water (lakes and rivers), such as lily pads.
    Water,
}

fn single() -> [u32; 2] {
    [1, 1]
}

fn middle() -> f32 {
    0.5
}

/// One kind of feature placement in a biome: a grid of square cells, at most
/// one feature per cell. Every layer with the same spacing shares one grid
/// across all biomes, so the biome at a cell's spot decides what stands there
/// and borders mix naturally.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct FeatureLayer {
    /// Width of a grid cell in blocks.
    pub spacing: u32,
    /// Chance that a cell has a feature.
    pub chance: f32,
    /// Feature IDs, picked by their weight.
    pub kinds: Vec<ContentId>,
}

fn check_cover(cover: &GroundCover, content: &Content) -> Result<(), String> {
    require(!cover.plant.is_empty(), "'ground_cover.plant' must list at least one plant")?;
    for plant in &cover.plant {
        check_variant(plant, content)?;
        require(content.block_of(plant).is_some_and(|block| block.plant), &format!("'ground_cover.plant': '{plant}' is not a plant block"))?;
    }
    check_chance("ground_cover.chance", cover.chance)?;
    check_chance("ground_cover.clumps", cover.clumps)?;
    check_range("ground_cover.height", cover.height, 1, 16)?;
    if let Some(vein) = &cover.vein {
        require(content.vein(vein.as_str()).is_some(), &format!("'ground_cover.vein': there is no vein '{vein}'"))?;
    }
    Ok(())
}

fn check_layer(layer: &FeatureLayer, content: &Content) -> Result<(), String> {
    require(layer.spacing >= 2, "'features.spacing' must be at least 2")?;
    check_chance("features.chance", layer.chance)?;
    require(!layer.kinds.is_empty(), "'features.kinds' must list at least one feature")?;
    for id in &layer.kinds {
        require(content.feature(id.as_str()).is_some(), &format!("'features.kinds': there is no feature '{id}'"))?;
    }
    Ok(())
}

impl Biome {
    /// The map color, checked at load.
    pub fn map_rgb(&self) -> Rgb {
        parse_hex(&self.map_color).expect("checked at load")
    }
}

fn check_patch(patch: &SurfacePatch, content: &Content) -> Result<(), String> {
    check_variant(&patch.block, content)?;
    check_chance("surface_patches.amount", patch.amount)?;
    check_lengths("surface_patches.", &[("size", patch.size)], 2.0)
}

fn check_strata(strata: &Strata, content: &Content) -> Result<(), String> {
    require(!strata.bands.is_empty(), "'strata.bands' must list at least one variant")?;
    strata.bands.iter().try_for_each(|band| check_variant(band, content))?;
    require(strata.band_height >= 1, "'strata.band_height' must be at least 1")?;
    require((1..=200).contains(&strata.depth), "'strata.depth' must be from 1 to 200 blocks")
}

pub(crate) fn parse_biome(text: &str, content: &Content) -> Result<Biome, String> {
    let biome: Biome = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!biome.name.trim().is_empty(), "'name' must not be empty")?;
    check_chance("temperature", biome.temperature)?;
    check_chance("humidity", biome.humidity)?;
    check_chance("variety", biome.variety)?;
    if let Some(landform) = &biome.landform {
        require(content.landform(landform.as_str()).is_some(), &format!("'landform': there is no landform '{landform}'"))?;
    }
    check_variant(&biome.surface, content)?;
    biome.surface_patches.iter().try_for_each(|patch| check_patch(patch, content))?;
    check_variant(&biome.soil, content)?;
    check_range("soil_depth", biome.soil_depth, 1, 16)?;
    if let Some(strata) = &biome.strata {
        check_strata(strata, content)?;
    }
    if let Some(ice) = &biome.frozen_water {
        require(biome.place == BiomePlace::Ocean, "'frozen_water' only works on an ocean biome: everything under water takes one")?;
        check_variant(ice, content)?;
    }
    for cover in &biome.ground_cover {
        check_cover(cover, content)?;
    }
    for (index, layer) in biome.features.iter().enumerate() {
        check_layer(layer, content)?;
        let repeated = biome.features[..index].iter().any(|earlier| earlier.spacing == layer.spacing);
        require(!repeated, &format!("'features': two layers use spacing {}; merge their kinds", layer.spacing))?;
    }
    require(parse_hex(&biome.map_color).is_some(), "'map_color' must be a '#rrggbb' color")?;
    check_biome_weather(&biome.weather)?;
    Ok(biome)
}
