use serde::Deserialize;

use super::biome::BiomePlace;
use super::check::{check_chance, check_lengths, check_range, check_variant, require};
use super::sky::{WorldSky, check_world_sky};
use crate::Content;
use crate::content_id::ContentId;
use crate::weather::{WorldWeather, check_world_weather};

/// Blocks along each side of a section. World sizes and heights are whole sections.
pub const SECTION_BLOCKS: u32 = 15;

/// A kind of world: its size, height, terrain, climate, biomes, caves and ore veins.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct WorldType {
    pub id: ContentId,
    pub name: String,
    /// Players start here, and the server creates this world on its first start.
    #[serde(default)]
    pub home: bool,
    /// Blocks along x and z. The world spans `-size / 2` to `size / 2 - 1` on both.
    pub size: u32,
    /// Blocks along y, from 0 at the bottom.
    pub height: u32,
    /// The water surface: blocks below it that the terrain leaves open are water.
    pub sea_level: u32,
    pub physics: Physics,
    pub terrain: Terrain,
    pub climate: Climate,
    /// Biome IDs. Each place gets the closest fitting one (see `Biome`).
    pub biomes: Vec<ContentId>,
    /// Landform IDs, shaped onto the terrain in this order (see `Landform`).
    #[serde(default)]
    pub landforms: Vec<ContentId>,
    pub caves: Caves,
    pub veins: VeinPlacement,
    /// Weather types, effects, wind and precipitation. Left out, the sky stays clear and still.
    #[serde(default)]
    pub weather: Option<WorldWeather>,
    /// Day and night: day length, daylight, the sun's path and the moons. Left out, the sun stays still.
    #[serde(default)]
    pub sky: Option<WorldSky>,
}

/// How things move in this world. The Moon has a sixth of Terra's gravity
/// and no air, so the same jump goes much higher and falls never slow down.
#[derive(Clone, Copy, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Physics {
    /// Downward acceleration in blocks per second squared.
    pub gravity: f32,
    /// Share of falling speed the air takes away each second (0 for no air).
    pub air_drag: f32,
}

/// The terrain generator a world uses. A new kind of terrain is a new
/// variant here plus its generator code, registered under the same name.
#[derive(Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Terrain {
    Realistic(Realistic),
}

/// Continents, oceans and eroded mountain ranges, shaped after real terrain.
/// Every length is in blocks.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Realistic {
    /// Rough width of a continent.
    pub continent_size: f32,
    /// Width of the open ocean all around the world's edge.
    pub ocean_border: f32,
    /// How far the deepest ocean floor sits below sea level.
    pub ocean_depth: f32,
    /// How far the highest peaks rise above sea level.
    pub mountain_height: f32,
    /// Height of the rolling hills on all land, in blocks (0 for none). Some
    /// areas are flatter than others; hills fade out at shores, rivers, lakes and landforms.
    pub hill_height: f32,
    /// Rough distance between hilltops, in blocks.
    pub hill_spacing: f32,
    /// Rough distance between neighboring mountain ridges.
    pub ridge_spacing: f32,
    /// Steeper ground than this (height change per block) shows bare stone instead of soil.
    pub cliff_slope: f32,
    pub stone: String,
    /// The liquid that fills everything open below sea level.
    pub water: String,
    /// Variant at the very bottom, such as `voxeltech:bedrock`.
    pub floor: String,
    /// `[thinnest, thickest]` floor layer.
    pub floor_depth: [u32; 2],
}

/// The climate maps biomes are picked from.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Climate {
    /// Rough distance in blocks over which temperature and humidity change.
    pub scale: f32,
    /// How much colder it gets per block above sea level (temperature runs from 0 to 1),
    /// so high mountains get cold biomes.
    pub cooling_per_block: f32,
}

/// Open caves carved out of the stone, from two kinds of 3D noise.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Caves {
    /// Rough size of the large open caverns.
    pub cavern_size: f32,
    /// Share of deep stone that caverns open up, from 0 to 1.
    pub cavern_amount: f32,
    /// Width of the winding tunnels.
    pub tunnel_width: f32,
    /// Rough distance between tunnels.
    pub tunnel_spacing: f32,
    /// Caves stay at least this far below the floor of any water.
    pub water_margin: u32,
    /// Caves stay above this height, clear of the floor.
    pub lowest: u32,
    /// Share of steep hillsides where caves break through to the surface, from 0 to 1.
    pub mouths: f32,
    pub ravines: Ravines,
}

/// Long, narrow cracks cut down from the surface.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Ravines {
    /// Rough distance between ravines, in blocks.
    pub spacing: f32,
    /// Widest opening at the surface, in blocks.
    pub width: f32,
    /// Deepest cut below the surface, in blocks.
    pub depth: f32,
}

/// Ore veins sit on a grid, at most one per cell, like GregTech's ore mixes.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct VeinPlacement {
    /// Width of a grid cell in chunks.
    pub spacing_chunks: u32,
    /// Chance that a cell has a vein.
    pub chance: f32,
    /// Vein IDs, picked by their weight.
    pub kinds: Vec<ContentId>,
    pub outcrops: Outcrops,
}

/// Big rocks pushing out of the ground above a vein, made of stone and that
/// vein's ores, so players can tell what lies below.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Outcrops {
    /// Chance that a vein shows rocks on the surface.
    pub chance: f32,
    /// `[fewest, most]` rocks above one vein.
    pub count: [u32; 2],
    /// `[smallest, largest]` rock radius in blocks.
    pub radius: [u32; 2],
    /// Share of a rock's blocks that are ore, from 0 to 1.
    pub ore: f32,
}

pub(crate) fn parse_world_type(text: &str, content: &Content) -> Result<WorldType, String> {
    let world: WorldType = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!world.name.trim().is_empty(), "'name' must not be empty")?;
    require(world.size > 0 && world.size.is_multiple_of(2 * SECTION_BLOCKS), "'size' must be a positive multiple of 30")?;
    require(world.height > 0 && world.height.is_multiple_of(SECTION_BLOCKS), "'height' must be a positive multiple of 15")?;
    require(world.sea_level < world.height, "'sea_level' must be below 'height'")?;
    require((0.0..=200.0).contains(&world.physics.gravity), "'physics.gravity' must be from 0 to 200 blocks per second squared")?;
    require((0.0..=10.0).contains(&world.physics.air_drag), "'physics.air_drag' must be from 0 to 10")?;
    match &world.terrain {
        Terrain::Realistic(terrain) => check_realistic(terrain, &world, content)?,
    }
    check_climate(&world.climate)?;
    check_landforms(&world.landforms, content)?;
    check_biomes(&world.biomes, &world.landforms, content)?;
    check_caves(&world.caves, world.height)?;
    check_veins(&world.veins, world.height, content)?;
    if let Some(weather) = &world.weather {
        check_world_weather(weather, content)?;
    }
    if let Some(sky) = &world.sky {
        check_world_sky(sky, content)?;
    }
    Ok(world)
}

fn check_realistic(terrain: &Realistic, world: &WorldType, content: &Content) -> Result<(), String> {
    for variant in [&terrain.stone, &terrain.water, &terrain.floor] {
        check_variant(variant, content)?;
    }
    check_range("terrain floor_depth", terrain.floor_depth, 1, 8)?;
    check_lengths("", &[("continent_size", terrain.continent_size), ("ridge_spacing", terrain.ridge_spacing), ("hill_spacing", terrain.hill_spacing)], 16.0)?;
    require(terrain.hill_height.is_finite() && (0.0..=60.0).contains(&terrain.hill_height), "'hill_height' must be from 0 to 60 blocks")?;
    require(
        terrain.ocean_border >= 0.0 && terrain.ocean_border * 2.0 < world.size as f32,
        "'ocean_border' must leave land in the middle",
    )?;
    require(terrain.cliff_slope > 0.0, "'cliff_slope' must be above 0")?;
    let floor = terrain.floor_depth[1] as f32;
    require(
        terrain.ocean_depth > 0.0 && (world.sea_level as f32) - terrain.ocean_depth > floor + 8.0,
        "'ocean_depth' must keep the ocean floor above the floor layer",
    )?;
    require(
        terrain.mountain_height > 0.0 && (world.sea_level as f32) + terrain.mountain_height + 32.0 <= world.height as f32,
        "the peaks must leave 32 blocks of sky for trees under 'height'",
    )
}

fn check_climate(climate: &Climate) -> Result<(), String> {
    check_lengths("climate.", &[("scale", climate.scale)], 16.0)?;
    require(climate.cooling_per_block >= 0.0, "'climate.cooling_per_block' must not be negative")
}

fn check_landforms(landforms: &[ContentId], content: &Content) -> Result<(), String> {
    for (index, id) in landforms.iter().enumerate() {
        require(content.landform(id.as_str()).is_some(), &format!("'landforms': there is no landform '{id}'"))?;
        require(!landforms[..index].contains(id), &format!("'landforms' lists '{id}' twice"))?;
    }
    Ok(())
}

/// Every place must get a biome: at least one land biome for any height and
/// landform, and one ocean biome. A biome's landform must be one the world shapes.
fn check_biomes(biomes: &[ContentId], landforms: &[ContentId], content: &Content) -> Result<(), String> {
    let mut places = Vec::new();
    for id in biomes {
        let biome = content.biome(id.as_str()).ok_or_else(|| format!("'biomes': there is no biome '{id}'"))?;
        if let Some(landform) = &biome.landform {
            require(landforms.contains(landform), &format!("biome '{id}' belongs to landform '{landform}', which 'landforms' does not list"))?;
            continue;
        }
        places.push((biome.place, biome.above));
    }
    let places: Vec<BiomePlace> = places.iter().filter(|&&(_, above)| above == 0).map(|&(place, _)| place).collect();
    require(places.contains(&BiomePlace::Land), "'biomes' needs at least one land biome without 'above'")?;
    require(places.contains(&BiomePlace::Ocean), "'biomes' needs at least one ocean biome")
}

fn check_caves(caves: &Caves, height: u32) -> Result<(), String> {
    check_lengths("caves.", &[("cavern_size", caves.cavern_size), ("tunnel_width", caves.tunnel_width), ("tunnel_spacing", caves.tunnel_spacing)], 1.0)?;
    check_chance("caves.cavern_amount", caves.cavern_amount)?;
    check_chance("caves.mouths", caves.mouths)?;
    let ravines = &caves.ravines;
    check_lengths("caves.ravines.", &[("spacing", ravines.spacing), ("width", ravines.width), ("depth", ravines.depth)], 1.0)?;
    require(caves.lowest < height, "'caves.lowest' must be below the world's height")
}

fn check_veins(veins: &VeinPlacement, height: u32, content: &Content) -> Result<(), String> {
    require(veins.spacing_chunks >= 1, "'veins.spacing_chunks' must be at least 1")?;
    check_chance("veins.chance", veins.chance)?;
    check_chance("veins.outcrops.chance", veins.outcrops.chance)?;
    check_chance("veins.outcrops.ore", veins.outcrops.ore)?;
    check_range("veins.outcrops.count", veins.outcrops.count, 1, 6)?;
    check_range("veins.outcrops.radius", veins.outcrops.radius, 1, 8)?;
    let half_cell = veins.spacing_chunks * SECTION_BLOCKS / 2;
    for id in &veins.kinds {
        let vein = content.vein(id.as_str()).ok_or_else(|| format!("'veins.kinds': there is no vein '{id}'"))?;
        require(vein.radius < half_cell, &format!("vein '{id}' has a radius too wide for a {half_cell}-block half cell"))?;
        require(vein.heights[1] + vein.thickness <= height, &format!("vein '{id}' reaches above the world's height of {height}"))?;
    }
    Ok(())
}
