//! World generation as a pure function: the same world, seed and position
//! always give the same blocks, and a chunk never waits for its neighbors
//! (Rule 4). `worldgen` stores the result on the server; `worldview` draws
//! maps of it with the same functions.

mod biomes;
mod caves;
mod climate;
mod columns;
mod cover;
mod features;
mod fluids;
mod landforms;
pub mod noise;
mod palette;
pub mod random;
mod relief;
mod rivers;
mod surface;
mod terrain;
mod veins;
mod work;

use content::{Content, CoverPlace, Rgb, SECTION_BLOCKS, WorldType};

pub use biomes::{BiomeKind, ClimateSample};
use biomes::BiomePlan;
use caves::{CaveColumn, CavePlan};
pub use climate::{ClimatePlan, ClimatePoint};
pub use columns::{BlockRun, ChunkColumns, Surface};
pub use work::QueryWork;
pub use features::{Part, PlacedFeature, Site, sample_feature};
use features::FeaturePlan;
pub use cover::Stack;
pub use palette::Palette;
pub use fluids::FluidColumn;
use fluids::{FluidMaterial, FluidSurface};
use noise::smoothstep;
use random::{SOIL, between, roll};
use rivers::{DrainageMap, RiverSample, carve_river, river_bank};
use terrain::TerrainPlan;
use veins::VeinPlan;

pub const AIR: u16 = 0;

const SIDE: usize = SECTION_BLOCKS as usize;
const BLOCKS_PER_SECTION: usize = SIDE * SIDE * SIDE;
/// How far apart the spawn search looks, and how far out it goes, in blocks.
const SPAWN_STEP: i64 = 64;
const SPAWN_SEARCH: i64 = 30_000;
/// How far past a river's edge its shore reaches, in blocks.
const RIVER_SHORE: f64 = 3.0;
/// Past a river's banks the rolling hills come back over this many blocks.
const HILL_RIVER_FADE: f64 = 40.0;

/// Everything needed to generate one world, with every variant already
/// turned into its palette number.
pub struct WorldPlan {
    seed: u64,
    height: i32,
    sea_level: i32,
    half_chunks: i32,
    terrain: TerrainPlan,
    biomes: BiomePlan,
    caves: CavePlan,
    veins: VeinPlan,
    features: FeaturePlan,
    drainage: DrainageMap,
}

/// One column of the world before caves, ores and features.
#[derive(Clone, Copy)]
pub struct Column {
    /// The y of the highest solid block.
    pub top: i32,
    /// Index into `WorldPlan::biomes`.
    pub biome: usize,
    pub climate: ClimateSample,
    /// From about -1 (deep ocean) through 0 (coast) to 1 (deep inland).
    pub continentalness: f64,
    /// Index into the world's landforms: the one that shows most here, if any.
    pub landform: Option<usize>,
    /// Fluid above the ground, including its source or falling material and frozen surface.
    pub fluid: Option<FluidColumn>,
    /// Bare stone on steep ground instead of the biome's soil.
    pub cliff: bool,
    /// Height change per block across the column, before rivers carve it.
    pub slope: f64,
    /// A surface patch with no plants (stone through grass) tops the column.
    pub bare: bool,
    caves: CaveColumn,
    surface: u16,
    soil: u16,
    soil_bottom: i32,
    floor_top: i32,
}

impl Column {
    pub fn visible_top(&self) -> i32 {
        self.fluid.map_or(self.top, |fluid| fluid.top)
    }
}

/// A cell of a generated section holding a later part of a block taking several cells (tall grass's upper half).
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub struct SectionPart {
    /// Its index in the section's blocks.
    pub cell: u16,
    pub part: u16,
}

/// A generated cell whose block axis is not upright.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SectionFacing {
    pub cell: u16,
    pub facing: content::Facing,
}

/// One generated section that is not all air.
pub struct GeneratedSection {
    pub chunk_x: i32,
    pub chunk_z: i32,
    pub level: u8,
    /// Palette numbers, x fastest, then z, then y.
    pub blocks: Vec<u16>,
    /// Which part of its block each later cell of a block taking several cells holds (tall grass's upper half);
    /// part 0 has no entry.
    pub parts: Vec<SectionPart>,
    pub facings: Vec<SectionFacing>,
}

impl WorldPlan {
    pub fn new(content: &Content, world_type: &WorldType, seed: u64, palette: &Palette) -> Result<Self, String> {
        let terrain = TerrainPlan::new(world_type, content, palette)?;
        let biomes = BiomePlan::new(&world_type.biomes, &world_type.landforms, &world_type.climate, content, palette)?;
        let drainage = DrainageMap::build(seed, world_type.size, |x, z| terrain.drainage_elevation(seed, x, z));
        Ok(Self {
            seed,
            height: world_type.height as i32,
            sea_level: world_type.sea_level as i32,
            half_chunks: (world_type.size / SECTION_BLOCKS / 2) as i32,
            terrain,
            caves: CavePlan::new(&world_type.caves),
            veins: VeinPlan::new(&world_type.veins, content, palette)?,
            features: FeaturePlan::new(biomes.kinds.iter().flat_map(|kind| &kind.features)),
            biomes,
            drainage,
        })
    }

    pub fn height(&self) -> i32 {
        self.height
    }

    pub fn sea_level(&self) -> i32 {
        self.sea_level
    }

    /// Whether a generated fluid sample belongs to the world's configured water.
    pub fn is_water(&self, fluid: &FluidColumn) -> bool {
        fluid.body == self.terrain.water.source || fluid.body == self.terrain.water.falling
    }

    /// Every landform the world uses, as name and map color, in the order `Column::landform` indexes.
    pub fn landforms(&self) -> Vec<(&str, Rgb)> {
        self.terrain.landforms().names_and_colors().collect()
    }

    /// Every biome the world uses, in the order `Column::biome` indexes.
    pub fn biomes(&self) -> &[BiomeKind] {
        &self.biomes.kinds
    }

    /// Whether the chunk lies inside the world border.
    pub fn contains_chunk(&self, chunk_x: i32, chunk_z: i32) -> bool {
        let inside = |chunk: i32| (-self.half_chunks..self.half_chunks).contains(&chunk);
        inside(chunk_x) && inside(chunk_z)
    }

    /// The column at `(x, z)`: its height, water, biome and layers.
    pub fn column(&self, x: i64, z: i64) -> Column {
        let (fx, fz) = (x as f64 + 0.5, z as f64 + 0.5);
        let shape = self.terrain.shape(self.seed, fx, fz);
        let water_line = self.column_water_line((fx, fz), &shape);
        let floor_top = self.terrain.floor_depth(self.seed, x, z);
        let top = (f64::from(self.sea_level) + water_line.ground).round() as i32;
        let top = top.clamp(floor_top + 1, self.height - 1);
        let water = water_line.water.map(|fluid| (f64::from(self.sea_level) + fluid.level).round() as i32).filter(|&level| level > top);
        let climate = self.biomes.climate(self.seed, fx, fz, water_line.ground);
        let above_water = water_line.ground - water_line.nearest_water;
        let biome = self.biomes.pick(self.seed, (fx, fz), water_line.ground, above_water, water.is_some(), climate, shape.landform);
        let kind = &self.biomes.kinds[biome];
        let fluid = shape.fluid.or(water_line.water).and_then(|surface| {
            let frozen = kind.frozen_water.filter(|_| surface.number == self.terrain.water.source);
            surface.column(self.sea_level, self.height, top, frozen)
        });
        let slope = self.slope(fx, fz, shape.elevation);
        let cliff = slope > self.terrain.cliff_slope();
        let patch = if cliff { None } else { surface::patch_at(self.seed, &kind.patches, fx, fz) };
        let soil_depth = between(roll(self.seed, SOIL, x, z, 0), kind.soil_depth) as i32;
        let (surface, soil, soil_bottom) = match (&kind.strata, cliff) {
            // Bare cliffs show the biome's rock bands from the top down.
            (Some(strata), true) => (strata.band(top), strata.band(top), top),
            (None, true) => (self.terrain.stone, self.terrain.stone, top - soil_depth + 1),
            (_, false) => (patch.map_or(kind.surface, |patch| patch.block), kind.soil, top - soil_depth + 1),
        };
        Column {
            top,
            biome,
            climate,
            continentalness: shape.continentalness,
            landform: shape.landform.map(|landform| landform.index),
            fluid,
            cliff,
            slope,
            bare: patch.is_some_and(|patch| !patch.plants),
            caves: self.caves.column(self.seed, (fx, fz), top, fluid.is_some(), cliff),
            surface,
            soil,
            soil_bottom,
            floor_top,
        }
    }

    /// The block at `(x, y, z)` in a column from `column(x, z)`: ground, water,
    /// caves, ravines and ore. Features are not included (see `generate_chunk`).
    pub fn block_at(&self, column: &Column, x: i64, y: i32, z: i64) -> u16 {
        self.block_with_ore(column, x, y, z, true, || self.ore_or_stone(x, y, z))
    }

    /// `carve` false leaves caves out, for far terrain deep under the surface where nobody sees them.
    fn block_with_ore(&self, column: &Column, x: i64, y: i32, z: i64, carve: bool, ore: impl FnOnce() -> u16) -> u16 {
        if y > column.top {
            return column.fluid.map_or(AIR, |fluid| fluid.block_at(y));
        }
        if y >= column.caves.ravine_floor {
            return AIR;
        }
        if y < column.floor_top {
            return self.terrain.floor();
        }
        if carve && self.is_cave(column, x, y, z) {
            return AIR;
        }
        self.ground_layer(column, y, ore)
    }

    /// How many drainage cells (256 blocks wide) drain through the column. For maps.
    pub fn flow_at(&self, x: i64, z: i64) -> f64 {
        self.drainage.flow_at(x as f64 + 0.5, z as f64 + 0.5)
    }

    /// The first spot near the world's center with dry, gentle ground, as `(x, z)`.
    pub fn find_spawn(&self) -> (i64, i64) {
        for ring in 0..=SPAWN_SEARCH / SPAWN_STEP {
            let reach = ring * SPAWN_STEP;
            let spot = ring_points(reach).find(|&(x, z)| self.good_spawn(x, z));
            if let Some(spot) = spot {
                return spot;
            }
        }
        (0, 0)
    }

    /// The plant stack growing on a column (grass, flowers, bamboo, lily pads), as
    /// the y of its lowest block and its blocks bottom up.
    pub fn ground_cover(&self, column: &Column, x: i64, z: i64) -> Option<(i32, Stack)> {
        self.try_ground_cover(column, x, z, &QueryWork::unlimited()).expect("unlimited ground cover")
    }

    fn try_ground_cover(&self, column: &Column, x: i64, z: i64, work: &QueryWork<'_>) -> Option<Option<(i32, Stack)>> {
        let Some((base, on)) = self.cover_spot(column) else { return Some(None); };
        let kinds = &self.biomes.kinds[column.biome].cover;
        let soil = if on == CoverPlace::Water { column.fluid.expect("water cover has fluid").surface } else { column.surface };
        let stack = cover::try_grow(self.seed, (x, z), kinds, (on, soil), |vein| self.vein_under(x, z, vein), work)?;
        Some(stack.map(|stack| (base, stack)))
    }

    /// Where a plant could grow on a column: dry, soft ground (not bare cliff stone),
    /// or the open surface of shallow inland water.
    fn cover_spot(&self, column: &Column) -> Option<(i32, CoverPlace)> {
        match column.fluid {
            None => self.dry_top(column).filter(|_| !column.cliff && !column.bare).map(|top| (top + 1, CoverPlace::Ground)),
            Some(fluid) => {
                let open = fluid.top > self.sea_level && fluid.top - column.top <= 3 && fluid.surface == self.terrain.water.source;
                open.then_some((fluid.top + 1, CoverPlace::Water))
            }
        }
    }

    /// Whether the vein with this ID lies under the column.
    fn vein_under(&self, x: i64, z: i64, vein: &str) -> bool {
        let (chunk_x, chunk_z) = chunk_of(x, z);
        self.veins.vein_for_chunk(self.seed, chunk_x, chunk_z).is_some_and(|placed| placed.id() == vein && placed.covers(self.seed, x, z))
    }

    /// The highest ore a vein puts in the column, if a vein crosses it. For maps.
    pub fn ore_in_column(&self, column: &Column, x: i64, z: i64) -> Option<u16> {
        let (chunk_x, chunk_z) = chunk_of(x, z);
        let vein = self.veins.vein_for_chunk(self.seed, chunk_x, chunk_z)?;
        vein.rows().rev().filter(|&y| y <= column.top).find_map(|y| vein.ore_at(self.seed, x, y, z))
    }

    /// Every feature (trees, rocks, vein outcrops) reaching into the square
    /// from `(x0, z0)` that is `width` blocks wide. Trees and rocks make room
    /// for the vein outcrops, so those around the square count too.
    pub fn features_near(&self, x0: i64, z0: i64, width: i64) -> Vec<PlacedFeature> {
        self.try_features_near(x0, z0, width, &QueryWork::unlimited()).expect("unlimited world features")
    }

    fn try_features_near(&self, x0: i64, z0: i64, width: i64, work: &QueryWork<'_>) -> Option<Vec<PlacedFeature>> {
        let margin = self.features.meeting_reach();
        let outcrops = self.try_outcrops_near(x0 - margin, z0 - margin, width + 2 * margin, work)?;
        let rocks = self.veins.try_outcrops_near(self.seed, x0, z0, width, work)?;
        let mut reaching = work.capacity(rocks.len())?;
        for rock in rocks { work.step()?; reaching.push((rock.x, rock.z)); }
        let mut features = self.features.try_features_near(self.seed, self.height, (x0, z0, width), &outcrops, |x, z| self.feature_site(x, z), work)?;
        append_outcrops(&mut features, outcrops, &reaching, work)?;
        Some(features)
    }

    fn try_outcrops_near(&self, x0: i64, z0: i64, width: i64, work: &QueryWork<'_>) -> Option<Vec<PlacedFeature>> {
        let rocks = self.veins.try_outcrops_near(self.seed, x0, z0, width, work)?;
        let mut features = Vec::new();
        for rock in rocks {
            work.step()?;
            let Some(top) = self.dry_top(&self.column(rock.x, rock.z)) else { continue; };
            let blocks = work.copied(&[self.terrain.stone])?;
            let feature = PlacedFeature::try_outcrop(self.seed, (rock.x, rock.z, top + 1), rock.radius, blocks, rock.ores, rock.share, work)?;
            work.push(&mut features, feature)?;
        }
        Some(features)
    }

    /// Every section of one chunk column that holds at least one block.
    pub fn generate_chunk(&self, chunk_x: i32, chunk_z: i32) -> Vec<GeneratedSection> {
        let columns::Composed { blocks, parts, facings } = self.compose_columns(origin(chunk_x, chunk_z), SIDE);
        blocks
            .chunks(BLOCKS_PER_SECTION)
            .enumerate()
            .filter(|(_, section)| section.iter().any(|&block| block != AIR))
            .map(|(level, section)| GeneratedSection {
                chunk_x,
                chunk_z,
                level: level as u8,
                blocks: section.to_vec(),
                facings: facings[level * BLOCKS_PER_SECTION..(level + 1) * BLOCKS_PER_SECTION]
                    .iter().enumerate()
                    .filter(|&(_, facing)| *facing != content::Facing::Up)
                    .map(|(cell, &facing)| SectionFacing { cell: cell as u16, facing })
                    .collect(),
                parts: parts
                    .iter()
                    .filter(|&&(index, _)| index / BLOCKS_PER_SECTION == level)
                    .map(|&(index, part)| SectionPart { cell: (index % BLOCKS_PER_SECTION) as u16, part })
                    .collect(),
            })
            .collect()
    }

    fn column_water_line(&self, (x, z): (f64, f64), shape: &terrain::Shape) -> WaterLine {
        match shape.fluid {
            Some(_) => WaterLine { ground: shape.elevation, water: None, nearest_water: 0.0 },
            None => self.water_line(x, z, shape.elevation, shape.hills),
        }
    }

    /// The ground under the water: rivers carve their beds and banks into it, and
    /// the sea, lakes and rivers set the water level.
    fn water_line(&self, x: f64, z: f64, elevation: f64, hills: f64) -> WaterLine {
        let lake = self.drainage.lake_near(x, z);
        let lake_level = lake.as_ref().map(|lake| lake.level);
        let river = self.drainage.river_near(x, z);
        let elevation = elevation - hills * (1.0 - hill_room(river.as_ref(), lake_level, elevation - hills));
        // Where a lake reaches, canyon cuts fill up to the lake's level (never past the
        // uncut ground): the river map never saw the cuts, so the lake would flood them
        // and stand as walls of water where they run on. The canyon floor meets the
        // lake dry, at the water line, and its walls run down to it.
        let elevation = match &lake {
            Some(lake) if lake.inside && elevation < lake.level => {
                elevation.max(self.terrain.drainage_elevation(self.seed, x, z).min(lake.level))
            }
            _ => elevation,
        };
        let sea = FluidSurface { level: 0.0, number: self.terrain.water.source };
        let mut line = WaterLine { ground: elevation, water: (elevation < 0.0).then_some(sea), nearest_water: 0.0 };
        if let Some(river) = river {
            line.carve_river(&river, self.terrain.water);
        }
        if let Some(lake) = lake {
            // The lake's bank closes it where the land around falls away, even where a
            // lower river runs by: the river's water stays under the bank.
            line.ground = line.ground.max(lake.bank);
            line.nearest_water = lake.level;
            let surface = FluidSurface { level: lake.level, number: self.terrain.water.source };
            line.water = FluidSurface::higher(line.water, (lake.inside && line.ground < lake.level).then_some(surface));
        }
        line
    }

    /// Height change per block across the column, before rivers carve it.
    fn slope(&self, x: f64, z: f64, elevation: f64) -> f64 {
        let elevation_at = |dx: f64, dz: f64| self.terrain.shape(self.seed, x + dx, z + dz).elevation;
        let (east, south) = (elevation_at(1.0, 0.0) - elevation, elevation_at(0.0, 1.0) - elevation);
        (east * east + south * south).sqrt()
    }

    /// Surface, then soil, then stone with its ores; near the surface, the
    /// biome's rock bands take the place of plain stone.
    fn ground_layer(&self, column: &Column, y: i32, ore: impl FnOnce() -> u16) -> u16 {
        if y == column.top {
            return column.surface;
        }
        if y >= column.soil_bottom {
            return column.soil;
        }
        let rock = ore();
        match &self.biomes.kinds[column.biome].strata {
            Some(strata) if rock == self.terrain.stone && y > column.top - strata.depth => strata.band(y),
            _ => rock,
        }
    }

    fn is_cave(&self, column: &Column, x: i64, y: i32, z: i64) -> bool {
        let depth = (column.top - y).max(column.caves.least_depth);
        y >= self.caves.lowest() && y <= column.caves.ceiling && self.caves.is_cave(self.seed, x, y, z, depth)
    }

    fn ore_or_stone(&self, x: i64, y: i32, z: i64) -> u16 {
        let (chunk_x, chunk_z) = chunk_of(x, z);
        let vein = self.veins.vein_for_chunk(self.seed, chunk_x, chunk_z);
        vein.and_then(|vein| vein.ore_at(self.seed, x, y, z)).unwrap_or(self.terrain.stone)
    }

    /// Dry, gentle ground with nothing (tree, rock) standing over it.
    fn good_spawn(&self, x: i64, z: i64) -> bool {
        let column = self.column(x, z);
        let dry = self.dry_top(&column).is_some_and(|top| top > self.sea_level + 2) && !column.cliff;
        dry && self.features_near(x, z, 1).is_empty()
    }

    /// The top block's y on dry, solid ground: no water, not under the sea, no ravine.
    fn dry_top(&self, column: &Column) -> Option<i32> {
        let solid = column.caves.ravine_floor > column.top;
        (column.fluid.is_none() && column.top >= self.sea_level && solid).then_some(column.top)
    }

    /// Features stand on the biome's own surface, on dry, gentle ground.
    pub fn feature_site(&self, x: i64, z: i64) -> Option<Site<'_>> {
        self.site_on(&self.column(x, z))
    }

    /// The site a column offers features: its dry, gentle top, with its biome's layers.
    fn site_on(&self, column: &Column) -> Option<Site<'_>> {
        let top = self.dry_top(column).filter(|_| !column.cliff)?;
        Some(Site { top, slope: column.slope, layers: &self.biomes.kinds[column.biome].features })
    }
}

/// Points on a square ring `reach` blocks from the center, `SPAWN_STEP` apart, in a fixed order.
fn ring_points(reach: i64) -> impl Iterator<Item = (i64, i64)> {
    let steps = (reach / SPAWN_STEP).max(1);
    let side = move |i: i64| -reach + 2 * reach * i / (2 * steps);
    (0..2 * steps).flat_map(move |i| [(side(i), -reach), (reach, side(i)), (-side(i), reach), (-reach, -side(i))])
}

/// Where water meets the ground at one column, in blocks above sea level.
struct WaterLine {
    ground: f64,
    /// The water surface, when water covers the ground here.
    water: Option<FluidSurface>,
    /// The closest water surface (river, lake, or the sea), for telling shores from dry land.
    nearest_water: f64,
}

impl WaterLine {
    /// Carves a river's bed and banks into the ground; its own edge is shore,
    /// not the whole valley around it. Under the sea its bed runs on into the
    /// sea floor, but its banks and water never raise it: they would build a
    /// strip of land, or a step of water, out into the sea.
    fn carve_river(&mut self, river: &RiverSample, material: FluidMaterial) {
        let (carved, river_water) = carve_river(self.ground, river);
        if self.ground < 0.0 {
            self.ground = carved.min(self.ground);
        } else {
            self.ground = carved;
            self.water = FluidSurface::higher(self.water, river_water.map(|_| river.water(material)));
        }
        if river.distance <= river.half_width + RIVER_SHORE {
            self.nearest_water = river.level();
        }
    }
}

/// How much room the rolling hills have at a column, from 0 to 1: none on a
/// river's banks, coming back over `HILL_RIVER_FADE` blocks past them, and none
/// on ground (`ground`, without the hills) at or just above a lake's level.
fn hill_room(river: Option<&RiverSample>, lake: Option<f64>, ground: f64) -> f64 {
    let by_river = river.map_or(1.0, |river| {
        let banks = river.half_width + river_bank(river.half_width);
        smoothstep(banks, banks + HILL_RIVER_FADE, river.distance)
    });
    let by_lake = lake.map_or(1.0, |level| smoothstep(level + 1.0, level + 6.0, ground));
    by_river * by_lake
}

fn chunk_of(x: i64, z: i64) -> (i32, i32) {
    (x.div_euclid(SIDE as i64) as i32, z.div_euclid(SIDE as i64) as i32)
}

fn origin(chunk_x: i32, chunk_z: i32) -> (i64, i64) {
    (i64::from(chunk_x) * SIDE as i64, i64::from(chunk_z) * SIDE as i64)
}

fn append_outcrops(features: &mut Vec<PlacedFeature>, outcrops: Vec<PlacedFeature>, reaching: &[(i64, i64)], work: &QueryWork<'_>) -> Option<()> {
    for rock in outcrops {
        if outcrop_reaches((rock.x, rock.z), reaching, work)? { work.push(features, rock)?; }
    }
    Some(())
}

fn outcrop_reaches(position: (i64, i64), reaching: &[(i64, i64)], work: &QueryWork<'_>) -> Option<bool> {
    for &other in reaching { work.step()?; if position == other { return Some(true); } }
    Some(false)
}
