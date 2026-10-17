//! World generation as a pure function: the same world, seed and position
//! always give the same blocks, and a chunk never waits for its neighbors
//! (Rule 4). `worldgen` stores the result on the server; `worldview` draws
//! maps of it with the same functions.

mod biomes;
mod caves;
mod climate;
mod cover;
mod features;
mod landforms;
pub mod noise;
mod palette;
pub mod random;
mod relief;
mod rivers;
mod surface;
mod terrain;
mod veins;

use content::{Content, CoverPlace, Rgb, SECTION_BLOCKS, WorldType};

pub use biomes::{BiomeKind, ClimateSample};
use biomes::BiomePlan;
use caves::{CaveColumn, CavePlan};
pub use climate::{ClimatePlan, ClimatePoint};
pub use features::{CanopySpan, Part, PlacedFeature, sample_feature};
use features::{FeaturePlan, Site};
pub use cover::Stack;
pub use palette::Palette;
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
    /// The y of the highest water block, when water (sea, lake or river) covers the ground.
    pub water: Option<i32>,
    /// Bare stone on steep ground instead of the biome's soil.
    pub cliff: bool,
    /// Height change per block across the column, before rivers carve it.
    pub slope: f64,
    /// A surface patch with no plants (stone through grass) tops the column.
    pub bare: bool,
    caves: CaveColumn,
    /// The top layer of water: the water itself, or ice where the biome freezes it.
    water_top: u16,
    surface: u16,
    soil: u16,
    soil_bottom: i32,
    floor_top: i32,
}

/// A plant taking several cells (tall grass) while a chunk column is built: its block and its cells' indexes in the
/// column's blocks, bottom up, part 0 first.
struct GrownPlant {
    number: u16,
    cells: Vec<usize>,
}

/// A cell of a generated section holding a later part of a block taking several cells (tall grass's upper half).
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub struct SectionPart {
    /// Its index in the section's blocks.
    pub cell: u16,
    pub part: u16,
}

/// The later parts of the plants taking several cells, as (index in the column's blocks, part), once every plant a
/// feature cut into (a rock over tall grass's lower half) is gone whole, so no half of one is left.
fn whole_plants(blocks: &mut [u16], plants: &[GrownPlant]) -> Vec<(usize, u16)> {
    let mut parts = Vec::new();
    for plant in plants {
        if plant.cells.iter().all(|&at| blocks[at] == plant.number) {
            parts.extend(plant.cells.iter().enumerate().skip(1).map(|(part, &at)| (at, part as u16)));
            continue;
        }
        for &at in &plant.cells {
            if blocks[at] == plant.number {
                blocks[at] = AIR;
            }
        }
    }
    parts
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
        let water_line = self.water_line(fx, fz, shape.elevation, shape.hills);
        let floor_top = self.terrain.floor_depth(self.seed, x, z);
        let top = (f64::from(self.sea_level) + water_line.ground).round() as i32;
        let top = top.clamp(floor_top + 1, self.height - 1);
        let water = water_line.water.map(|level| (f64::from(self.sea_level) + level).round() as i32).filter(|&level| level > top);
        let climate = self.biomes.climate(self.seed, fx, fz, water_line.ground);
        let above_water = water_line.ground - water_line.nearest_water;
        let biome = self.biomes.pick(self.seed, (fx, fz), water_line.ground, above_water, water.is_some(), climate, shape.landform);
        let kind = &self.biomes.kinds[biome];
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
            water,
            cliff,
            slope,
            bare: patch.is_some_and(|patch| !patch.plants),
            caves: self.caves.column(self.seed, (fx, fz), top, water.is_some(), cliff),
            water_top: kind.frozen_water.unwrap_or(self.terrain.water),
            surface,
            soil,
            soil_bottom,
            floor_top,
        }
    }

    /// The block at `(x, y, z)` in a column from `column(x, z)`: ground, water,
    /// caves, ravines and ore. Features are not included (see `generate_chunk`).
    pub fn block_at(&self, column: &Column, x: i64, y: i32, z: i64) -> u16 {
        if y > column.top {
            return self.water_or_air(column, y);
        }
        if y >= column.caves.ravine_floor {
            return AIR;
        }
        if y < column.floor_top {
            return self.terrain.floor();
        }
        if self.is_cave(column, x, y, z) {
            return AIR;
        }
        self.ground_layer(column, x, y, z)
    }

    /// Above the ground: water up to its level (ice on top where the biome freezes it), then air.
    fn water_or_air(&self, column: &Column, y: i32) -> u16 {
        match column.water {
            Some(level) if y == level => column.water_top,
            Some(level) if y < level => self.terrain.water,
            _ => AIR,
        }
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
        let (base, on) = self.cover_spot(column)?;
        let kinds = &self.biomes.kinds[column.biome].cover;
        let stack = cover::grow(self.seed, (x, z), kinds, on, |vein| self.vein_under(x, z, vein))?;
        Some((base, stack))
    }

    /// Where a plant could grow on a column: dry, soft ground (not bare cliff stone),
    /// or the open surface of shallow inland water.
    fn cover_spot(&self, column: &Column) -> Option<(i32, CoverPlace)> {
        match column.water {
            None => self.dry_top(column).filter(|_| !column.cliff && !column.bare).map(|top| (top + 1, CoverPlace::Ground)),
            Some(level) => {
                let open = level > self.sea_level && level - column.top <= 3 && column.water_top == self.terrain.water;
                open.then_some((level + 1, CoverPlace::Water))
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
        let margin = self.features.meeting_reach();
        let mut outcrops = self.outcrops_near(x0 - margin, z0 - margin, width + 2 * margin);
        let reaching: Vec<(i64, i64)> = self.veins.outcrops_near(self.seed, x0, z0, width).iter().map(|rock| (rock.x, rock.z)).collect();
        let mut features = self.features.features_near(self.seed, self.height, (x0, z0, width), &outcrops, |x, z| self.feature_site(x, z));
        outcrops.retain(|rock| reaching.contains(&(rock.x, rock.z)));
        features.append(&mut outcrops);
        features
    }

    fn outcrops_near(&self, x0: i64, z0: i64, width: i64) -> Vec<PlacedFeature> {
        let rocks = self.veins.outcrops_near(self.seed, x0, z0, width).into_iter();
        rocks
            .filter_map(|rock| {
                let top = self.dry_top(&self.column(rock.x, rock.z))?;
                let spot = (rock.x, rock.z, top + 1);
                Some(PlacedFeature::outcrop(self.seed, spot, rock.radius, vec![self.terrain.stone], rock.ores, rock.share))
            })
            .collect()
    }

    /// A cheap crown-only summary, checking one cell per feature grid.
    pub fn representative_canopy(&self, x: i64, z: i64) -> Option<CanopySpan> {
        self.features.representative_canopy(self.seed, self.height, (x, z), |x, z| self.feature_site(x, z))
    }

    /// Every section of one chunk column that holds at least one block.
    pub fn generate_chunk(&self, chunk_x: i32, chunk_z: i32) -> Vec<GeneratedSection> {
        let (mut blocks, plants) = self.ground(chunk_x, chunk_z);
        self.add_features(chunk_x, chunk_z, &mut blocks);
        let parts = whole_plants(&mut blocks, &plants);
        blocks
            .chunks(BLOCKS_PER_SECTION)
            .enumerate()
            .filter(|(_, section)| section.iter().any(|&block| block != AIR))
            .map(|(level, section)| GeneratedSection {
                chunk_x,
                chunk_z,
                level: level as u8,
                blocks: section.to_vec(),
                parts: parts
                    .iter()
                    .filter(|&&(index, _)| index / BLOCKS_PER_SECTION == level)
                    .map(|&(index, part)| SectionPart { cell: (index % BLOCKS_PER_SECTION) as u16, part })
                    .collect(),
            })
            .collect()
    }

    /// The ground under the water: rivers carve their beds and banks into it, and
    /// the sea, lakes and rivers set the water level.
    fn water_line(&self, x: f64, z: f64, elevation: f64, hills: f64) -> WaterLine {
        let lake = self.drainage.lake_level(x, z);
        let river = self.drainage.river_near(x, z);
        let elevation = elevation - hills * (1.0 - hill_room(river.as_ref(), lake, elevation - hills));
        // Where a lake reaches, canyon cuts fill up to the lake's level (never past the
        // uncut ground): the river map never saw the cuts, so the lake would flood them
        // and stand as walls of water where they run on. The canyon floor meets the
        // lake dry, at the water line, and its walls run down to it.
        let elevation = match lake {
            Some(level) if elevation < level => elevation.max(self.terrain.drainage_elevation(self.seed, x, z).min(level)),
            _ => elevation,
        };
        let mut line = WaterLine { ground: elevation, water: (elevation < 0.0).then_some(0.0), nearest_water: 0.0 };
        if let Some(river) = river {
            line.carve_river(&river);
        }
        if let Some(lake) = lake {
            line.nearest_water = lake;
            line.water = higher(line.water, (line.ground < lake).then_some(lake));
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
    fn ground_layer(&self, column: &Column, x: i64, y: i32, z: i64) -> u16 {
        if y == column.top {
            return column.surface;
        }
        if y >= column.soil_bottom {
            return column.soil;
        }
        let rock = self.ore_or_stone(x, y, z);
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
        (column.water.is_none() && column.top >= self.sea_level && solid).then_some(column.top)
    }

    /// Features stand on the biome's own surface, on dry, gentle ground.
    fn feature_site(&self, x: i64, z: i64) -> Option<Site<'_>> {
        let column = self.column(x, z);
        let top = self.dry_top(&column).filter(|_| !column.cliff)?;
        Some(Site { top, slope: column.slope, layers: &self.biomes.kinds[column.biome].features })
    }

    /// The whole column of terrain, water, caves, ore and ground cover, laid out
    /// like stacked sections: x fastest, then z, then y, with the plants taking
    /// several cells (tall grass) it grew.
    fn ground(&self, chunk_x: i32, chunk_z: i32) -> (Vec<u16>, Vec<GrownPlant>) {
        let (x0, z0) = origin(chunk_x, chunk_z);
        let mut blocks = vec![AIR; SIDE * SIDE * self.height as usize];
        let mut plants = Vec::new();
        for local_z in 0..SIDE {
            for local_x in 0..SIDE {
                let (x, z) = (x0 + local_x as i64, z0 + local_z as i64);
                let column = self.column(x, z);
                for y in 0..=column.top.max(column.water.unwrap_or(0)).min(self.height - 1) {
                    blocks[index(local_x, y as usize, local_z)] = self.block_at(&column, x, y, z);
                }
                plants.extend(self.grow_cover(&column, (x, z), (local_x, local_z), &mut blocks));
            }
        }
        (blocks, plants)
    }

    /// Writes the plant stack growing on a column into its blocks, and gives it back when it is one plant taking
    /// several cells (tall grass), which grows whole or not at all.
    fn grow_cover(&self, column: &Column, (x, z): (i64, i64), (local_x, local_z): (usize, usize), blocks: &mut [u16]) -> Option<GrownPlant> {
        let (base, stack) = self.ground_cover(column, x, z)?;
        if stack.whole && base + stack.blocks.len() as i32 > self.height {
            return None;
        }
        let cells: Vec<usize> = (base..self.height).take(stack.blocks.len()).map(|y| index(local_x, y as usize, local_z)).collect();
        for (&at, &plant) in cells.iter().zip(&stack.blocks) {
            blocks[at] = plant;
        }
        stack.whole.then(|| GrownPlant { number: stack.blocks[0], cells })
    }

    /// Carved blocks (pools) go in first, then soft ones (leaves) fill only air,
    /// then solid ones (logs, rock), so leaves never cut into the ground, a pool
    /// never cuts a tree, and overlapping features give the same result in any chunk.
    fn add_features(&self, chunk_x: i32, chunk_z: i32, blocks: &mut [u16]) {
        let (x0, z0) = origin(chunk_x, chunk_z);
        let features = self.features_near(x0, z0, SIDE as i64);
        for pass in Part::ORDER {
            for feature in &features {
                feature.blocks(|x, y, z, block, part| {
                    if part == pass {
                        self.put_feature_block(blocks, (x - x0, y, z - z0), block, part);
                    }
                });
            }
        }
    }

    /// Puts one feature block at a position inside the chunk (`local x, y, local z`):
    /// soft blocks only into air, carved and solid ones over anything.
    fn put_feature_block(&self, blocks: &mut [u16], (local_x, y, local_z): (i64, i32, i64), block: u16, part: Part) {
        let inside = |local: i64| (0..SIDE as i64).contains(&local);
        if !inside(local_x) || !inside(local_z) || !(0..self.height).contains(&y) {
            return;
        }
        let slot = &mut blocks[index(local_x as usize, y as usize, local_z as usize)];
        if part.writes_over(*slot) {
            *slot = block;
        }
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
    water: Option<f64>,
    /// The closest water surface (river, lake, or the sea), for telling shores from dry land.
    nearest_water: f64,
}

impl WaterLine {
    /// Carves a river's bed and banks into the ground; its own edge is shore,
    /// not the whole valley around it. Under the sea its bed runs on into the
    /// sea floor, but its banks and water never raise it: they would build a
    /// strip of land, or a step of water, out into the sea.
    fn carve_river(&mut self, river: &RiverSample) {
        let (carved, river_water) = carve_river(self.ground, river);
        if self.ground < 0.0 {
            self.ground = carved.min(self.ground);
        } else {
            self.ground = carved;
            self.water = higher(self.water, river_water);
        }
        if river.distance <= river.half_width + RIVER_SHORE {
            self.nearest_water = river.level;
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

/// The higher of two optional water levels.
fn higher(a: Option<f64>, b: Option<f64>) -> Option<f64> {
    match (a, b) {
        (Some(a), Some(b)) => Some(a.max(b)),
        (a, b) => a.or(b),
    }
}

fn chunk_of(x: i64, z: i64) -> (i32, i32) {
    (x.div_euclid(SIDE as i64) as i32, z.div_euclid(SIDE as i64) as i32)
}

fn origin(chunk_x: i32, chunk_z: i32) -> (i64, i64) {
    (i64::from(chunk_x) * SIDE as i64, i64::from(chunk_z) * SIDE as i64)
}

fn index(local_x: usize, y: usize, local_z: usize) -> usize {
    local_x + SIDE * (local_z + SIDE * y)
}
