use serde::Deserialize;

use super::check::{check_chance, check_lengths, check_range, require};
use crate::content_id::ContentId;
use crate::model::{Rgb, parse_hex};
use crate::Content;

/// A landform: a shape the ground takes in some regions of a world, on top of
/// its terrain (terraced mesas, spire fields, canyons, volcanoes, dunes, sea
/// cliffs, fjords, atolls, sinkholes). Biomes can belong to one, and win where it stands.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Landform {
    pub id: ContentId,
    pub name: String,
    pub region: Region,
    /// The climate it appears in, before the cold of height.
    pub climate: LandformClimate,
    /// Its color on worldview's landform map, as `#rrggbb`.
    pub map_color: String,
    pub shape: LandformShape,
}

/// Where the landform stands: blotches of noise about `size` blocks wide, on
/// the kind of ground `place` names.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Region {
    pub size: f32,
    /// From 0 (nowhere) to 1 (nearly everywhere its climate allows).
    pub amount: f32,
    #[serde(default)]
    pub place: RegionPlace,
}

/// The kind of ground a landform stands on.
#[derive(Clone, Copy, Default, Deserialize, PartialEq)]
#[serde(rename_all = "lowercase")]
pub enum RegionPlace {
    /// Land away from the sea; it fades out toward the coast.
    #[default]
    Inland,
    /// A band across the shoreline: the last of the land and the first of the sea.
    Coast,
    /// Shallow seas over the continental shelf, away from the coast and the deep ocean.
    Sea,
}

/// `[low, high]` temperature and humidity, each from 0 to 1.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct LandformClimate {
    pub temperature: [f32; 2],
    pub humidity: [f32; 2],
}

/// What the landform does to the ground. A new kind is a new variant here plus
/// its drawing code in the generator (`worldgen/src/generate/landforms/`).
#[derive(Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum LandformShape {
    Terraces(TerraceShape),
    Spires(SpireFieldShape),
    Canyons(CanyonShape),
    Volcanoes(VolcanoShape),
    Dunes(DuneShape),
    SeaCliffs(SeaCliffShape),
    Fjords(FjordShape),
    Atolls(AtollShape),
    Sinkholes(SinkholeShape),
}

/// Raised land cut into flat steps: mesas and stepped valleys.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct TerraceShape {
    /// Blocks the ground rises in the middle of a region.
    pub lift: f32,
    /// Height of one step, in blocks.
    pub step: f32,
    /// Share of each step that stays flat, from 0 (smooth slopes) to 1 (sheer walls).
    pub flat: f32,
}

/// Rock towers standing close together, flat on top.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SpireFieldShape {
    /// Distance between towers, in blocks; at most one stands in each square this wide.
    pub spacing: f32,
    /// Chance that a square has a tower.
    pub chance: f32,
    /// `[thinnest, widest]` radius in blocks.
    pub radius: [u32; 2],
    /// `[shortest, tallest]` height above the ground around it.
    pub height: [u32; 2],
}

/// Raised land cut by a network of winding, steep-walled canyons.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct CanyonShape {
    /// Blocks the ground rises in the middle of a region.
    pub lift: f32,
    /// How deep the canyons cut, in blocks.
    pub depth: f32,
    /// Width of a canyon at the top, in blocks.
    pub width: f32,
    /// Rough distance between canyons, in blocks.
    pub spacing: f32,
}

/// Lone cones with a crater, at most one in each square `spacing` wide.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct VolcanoShape {
    pub spacing: f32,
    /// `[smallest, largest]` radius at the foot, in blocks.
    pub radius: [u32; 2],
    /// `[lowest, highest]` rim above the ground around it.
    pub height: [u32; 2],
    /// The crater's radius, as a share of the foot's.
    pub crater: f32,
    #[serde(default)]
    pub lava: Option<VolcanoLava>,
}

/// A crater's fluid, its possible fill levels, and its overflowing outlets.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct VolcanoLava {
    pub fluid: ContentId,
    /// Share of the depth between the crater floor and rim.
    pub fill: [f32; 2],
    pub overflow_chance: f32,
    /// Width of a lava channel in blocks.
    pub flow_width: [u32; 2],
}

/// Wind-shaped sand ridges, a gentle slope on the windward side and a steep lee side.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct DuneShape {
    /// Height of the tallest ridges, in blocks.
    pub height: f32,
    /// Distance between ridges, in blocks (at least three heights). A lee side can still be
    /// steeper than the biome's cliffs, so give the biome `strata` of sand to keep it sand.
    pub spacing: f32,
}

/// The land along the coast rises to a cliff top with a sheer drop at the
/// shoreline, and sea stacks stand in the water in front.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SeaCliffShape {
    /// Height of the cliff top above sea level, in blocks.
    pub height: f32,
    /// Distance between sea stacks, in blocks; at most one stands in each square this wide.
    pub stack_spacing: f32,
    /// Chance that a square has a stack.
    pub stack_chance: f32,
    /// `[thinnest, widest]` stack radius in blocks.
    pub stack_radius: [u32; 2],
}

/// Coastal land raised into high walls, cut by winding channels below sea level that the sea fills.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct FjordShape {
    /// Blocks the land rises along the coast.
    pub lift: f32,
    /// How far below sea level the channels reach, in blocks.
    pub depth: f32,
    /// Width of a channel, in blocks.
    pub width: f32,
    /// Rough distance between channels, in blocks (at least four widths).
    pub spacing: f32,
}

/// Ring islands with gaps, around a shallow lagoon, at most one per square `spacing` wide.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct AtollShape {
    pub spacing: f32,
    /// `[smallest, largest]` radius of the ring, in blocks.
    pub radius: [u32; 2],
    /// Width of the ring of islands and reef, in blocks.
    pub ring_width: f32,
    /// Depth of the lagoon's water inside the ring, in blocks.
    pub lagoon_depth: f32,
}

/// Round pits with steep walls, at most one in each square `spacing` wide. A
/// pit reaching below sea level fills with water (a cenote).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SinkholeShape {
    pub spacing: f32,
    /// Chance that a square has a pit.
    pub chance: f32,
    /// `[narrowest, widest]` radius in blocks.
    pub radius: [u32; 2],
    /// `[shallowest, deepest]` in blocks below the ground around it.
    pub depth: [u32; 2],
}

/// Atolls reach this far past their ring, in blocks, as the reef slopes down to the sea floor.
pub const ATOLL_REEF: f32 = 90.0;

impl Landform {
    /// The map color, checked at load.
    pub fn map_rgb(&self) -> Rgb {
        parse_hex(&self.map_color).expect("checked at load")
    }
}

pub(crate) fn parse_landform(text: &str, content: &Content) -> Result<Landform, String> {
    let landform: Landform = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!landform.name.trim().is_empty(), "'name' must not be empty")?;
    check_lengths("region.", &[("size", landform.region.size)], 64.0)?;
    check_chance("region.amount", landform.region.amount)?;
    check_climate_range("climate.temperature", landform.climate.temperature)?;
    check_climate_range("climate.humidity", landform.climate.humidity)?;
    require(parse_hex(&landform.map_color).is_some(), "'map_color' must be a '#rrggbb' color")?;
    match &landform.shape {
        LandformShape::Terraces(terraces) => check_terraces(terraces)?,
        LandformShape::Spires(spires) => check_spires(spires)?,
        LandformShape::Canyons(canyons) => check_canyons(canyons)?,
        LandformShape::Volcanoes(volcanoes) => check_volcanoes(volcanoes, content)?,
        LandformShape::Dunes(dunes) => check_dunes(dunes)?,
        LandformShape::SeaCliffs(cliffs) => check_sea_cliffs(cliffs)?,
        LandformShape::Fjords(fjords) => check_fjords(fjords)?,
        LandformShape::Atolls(atolls) => check_atolls(atolls)?,
        LandformShape::Sinkholes(sinkholes) => check_sinkholes(sinkholes)?,
    }
    Ok(landform)
}

fn check_climate_range(field: &str, [low, high]: [f32; 2]) -> Result<(), String> {
    require((0.0..=1.0).contains(&low) && low <= high && high <= 1.0, &format!("'{field}' must be [low, high] from 0 to 1"))
}

fn check_terraces(terraces: &TerraceShape) -> Result<(), String> {
    require(terraces.lift.is_finite() && (0.0..=150.0).contains(&terraces.lift), "'terraces.lift' must be from 0 to 150 blocks")?;
    check_lengths("terraces.", &[("step", terraces.step)], 2.0)?;
    check_chance("terraces.flat", terraces.flat)
}

fn check_spires(spires: &SpireFieldShape) -> Result<(), String> {
    check_chance("spires.chance", spires.chance)?;
    check_range("spires.radius", spires.radius, 2, 40)?;
    check_range("spires.height", spires.height, 4, 160)?;
    // A tower stays inside the squares around its own, so a column only looks at its neighbors.
    require(spires.spacing >= 2.0 * spires.radius[1] as f32 + 2.0, "'spires.spacing' must be at least twice the widest radius plus 2")
}

fn check_canyons(canyons: &CanyonShape) -> Result<(), String> {
    require(canyons.lift.is_finite() && (0.0..=150.0).contains(&canyons.lift), "'canyons.lift' must be from 0 to 150 blocks")?;
    check_lengths("canyons.", &[("depth", canyons.depth), ("width", canyons.width)], 2.0)?;
    require(canyons.spacing >= 4.0 * canyons.width, "'canyons.spacing' must be at least four times 'canyons.width'")
}

fn check_volcanoes(volcanoes: &VolcanoShape, content: &Content) -> Result<(), String> {
    check_range("volcanoes.radius", volcanoes.radius, 16, 1200)?;
    check_range("volcanoes.height", volcanoes.height, 8, 250)?;
    require((0.0..=0.6).contains(&volcanoes.crater), "'volcanoes.crater' must be from 0 to 0.6")?;
    require(volcanoes.spacing >= 2.0 * volcanoes.radius[1] as f32 + 2.0, "'volcanoes.spacing' must be at least twice the widest radius plus 2")?;
    if let Some(lava) = &volcanoes.lava {
        check_volcano_lava(lava, volcanoes, content)?;
    }
    Ok(())
}

fn check_volcano_lava(lava: &VolcanoLava, volcanoes: &VolcanoShape, content: &Content) -> Result<(), String> {
    let block = content.block(lava.fluid.as_str()).ok_or_else(|| format!("no fluid '{}'", lava.fluid))?;
    require(block.fluid.is_some(), "'volcanoes.lava.fluid' must name a fluid")?;
    require(volcanoes.crater > 0.0, "a volcano with lava needs a crater")?;
    check_climate_range("volcanoes.lava.fill", lava.fill)?;
    check_chance("volcanoes.lava.overflow_chance", lava.overflow_chance)?;
    check_range("volcanoes.lava.flow_width", lava.flow_width, 2, 24)
}

fn check_dunes(dunes: &DuneShape) -> Result<(), String> {
    require(dunes.height.is_finite() && (2.0..=60.0).contains(&dunes.height), "'dunes.height' must be from 2 to 60 blocks")?;
    require(dunes.spacing >= 3.0 * dunes.height, "'dunes.spacing' must be at least three times 'dunes.height'")
}

fn check_sea_cliffs(cliffs: &SeaCliffShape) -> Result<(), String> {
    require(cliffs.height.is_finite() && (4.0..=120.0).contains(&cliffs.height), "'sea_cliffs.height' must be from 4 to 120 blocks")?;
    check_chance("sea_cliffs.stack_chance", cliffs.stack_chance)?;
    check_range("sea_cliffs.stack_radius", cliffs.stack_radius, 2, 20)?;
    require(
        cliffs.stack_spacing >= 2.0 * cliffs.stack_radius[1] as f32 + 2.0,
        "'sea_cliffs.stack_spacing' must be at least twice the widest stack radius plus 2",
    )
}

fn check_fjords(fjords: &FjordShape) -> Result<(), String> {
    require(fjords.lift.is_finite() && (0.0..=150.0).contains(&fjords.lift), "'fjords.lift' must be from 0 to 150 blocks")?;
    require(fjords.depth.is_finite() && (2.0..=100.0).contains(&fjords.depth), "'fjords.depth' must be from 2 to 100 blocks")?;
    check_lengths("fjords.", &[("width", fjords.width)], 2.0)?;
    require(fjords.spacing >= 4.0 * fjords.width, "'fjords.spacing' must be at least four times 'fjords.width'")
}

fn check_atolls(atolls: &AtollShape) -> Result<(), String> {
    check_range("atolls.radius", atolls.radius, 16, 600)?;
    require(atolls.ring_width.is_finite() && (2.0..=60.0).contains(&atolls.ring_width), "'atolls.ring_width' must be from 2 to 60 blocks")?;
    require(atolls.lagoon_depth.is_finite() && (1.0..=30.0).contains(&atolls.lagoon_depth), "'atolls.lagoon_depth' must be from 1 to 30 blocks")?;
    let reach = atolls.radius[1] as f32 + atolls.ring_width + ATOLL_REEF;
    require(atolls.spacing >= 2.0 * reach, "'atolls.spacing' must be at least twice the largest radius plus the ring width plus 90 (the reef)")
}

fn check_sinkholes(sinkholes: &SinkholeShape) -> Result<(), String> {
    check_chance("sinkholes.chance", sinkholes.chance)?;
    check_range("sinkholes.radius", sinkholes.radius, 2, 40)?;
    check_range("sinkholes.depth", sinkholes.depth, 4, 120)?;
    require(sinkholes.spacing >= 2.0 * sinkholes.radius[1] as f32 + 2.0, "'sinkholes.spacing' must be at least twice the widest radius plus 2")
}
