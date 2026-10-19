//! Far terrain after Voxy. The world is cut into cubes of 30 by 30 by 30 cells; at level L a cell
//! is 2^L blocks on each side, so each level is twice as coarse as the one below. A tile is one
//! level's stack of cubes (nodes) over a 30 by 30 cell square: a level 0 tile is 2 by 2 chunk
//! columns. Tiles come straight from the world generator, sampled per cell, so any tile anywhere
//! costs the same and stays a pure function of the seed, the edited sections and its position.
//!
//! A cell takes the most solid block inside it, the highest one on a tie, as Voxy's mips do. Air
//! that reaches the sky carries light, which spreads into cave mouths and under overhangs; caves
//! sealed off inside the tile are left out. Faces between solid cells and open air, and water
//! under open air, are merged into rectangles and packed into 8-byte quads, grouped by direction
//! so the game skips the groups facing away from the camera.

mod blocks;
mod cells;
mod columns;
mod fluid;
mod light;
mod planet;
mod quads;
mod select;
mod shapes;

use content::Content;
use std::sync::Arc;
use mesher::Mesher;
use worldgen::generate::{Palette, WorldPlan};

pub use planet::Planet;
pub use quads::{BUCKETS, NodeMesh, Quad, Surface, WATER_BUCKET};
pub use select::{TileMetadata, View, Wanted, select, select_with_metadata};

/// Cells along each side of a tile, and along the height of each of its nodes.
pub const TILE_CELLS: i32 = 30;
/// The coarsest level: a cell of 8192 blocks, a tile of 245,760.
pub const MAX_LEVEL: u8 = 13;

/// A tile: its level and its place among that level's tiles (`x` east, `z` south).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct TileKey {
    pub level: u8,
    pub x: i32,
    pub z: i32,
}

impl TileKey {
    /// Blocks along one side of one cell.
    pub fn cell(self) -> i64 {
        1 << self.level
    }

    /// Blocks along one side of the tile.
    pub fn side(self) -> i64 {
        i64::from(TILE_CELLS) << self.level
    }

    /// The tile's west and north edges, in blocks.
    pub fn origin(self) -> (i64, i64) {
        (i64::from(self.x) * self.side(), i64::from(self.z) * self.side())
    }
}

/// A section players edited: its blocks replace the generated ones.
pub struct EditedSection<'a> {
    pub chunk_x: i32,
    pub chunk_z: i32,
    pub level: i32,
    /// 3375 palette numbers: x fastest, then z, then y.
    pub blocks: &'a [u16],
    /// Dense facings and parts in the same order, or empty for up and part zero.
    pub facings: &'a [u8],
    pub parts: &'a [u16],
}

/// A tile's meshes: one per node holding any quads, bottom up.
pub struct TileMesh {
    pub nodes: Vec<NodeMesh>,
    /// World generator columns read to make it.
    pub samples: usize,
    /// Seconds spent reading columns, spreading light and meshing.
    pub seconds: [f64; 3],
    /// Estimated within-cell reconstruction disagreement, in blocks. Not the tile's render height span.
    pub detail_error: i32,
}

/// The world generator of one world and what far terrain needs to know about its blocks.
pub struct Horizon {
    plan: Arc<WorldPlan>,
    blocks: blocks::BlockTable,
    half_size: i64,
    height: i32,
    sea_level: i32,
}

impl Horizon {
    pub fn new(content: &Content, palette: &[(u16, String)], seed: u64, mesher: &Mesher) -> Result<Self, String> {
        let world = content.home_world_type();
        let numbers = Palette::new(palette.iter().map(|(number, id)| (id.clone(), *number)));
        let plan = Arc::new(WorldPlan::new(content, world, seed, &numbers)?);
        Ok(Self::with_plan(content, palette, plan, mesher))
    }

    pub fn with_plan(content: &Content, palette: &[(u16, String)], plan: Arc<WorldPlan>, mesher: &Mesher) -> Self {
        let world = content.home_world_type();
        Self {
            plan,
            blocks: blocks::BlockTable::new(mesher, palette.iter().map(|(number, _)| *number)),
            half_size: i64::from(world.size / 2),
            height: world.height as i32,
            sea_level: world.sea_level as i32,
        }
    }

    /// The world's height in blocks.
    pub fn height(&self) -> i32 {
        self.height
    }

    /// Half the world's width in blocks: it spans -half to half on x and z.
    pub fn half_size(&self) -> i64 {
        self.half_size
    }

    /// The sea's height in blocks.
    pub fn sea_level(&self) -> i32 {
        self.sea_level
    }

    /// Builds one tile, reading at most `samples` by `samples` generator columns per cell (a level 0
    /// cell reads its one column), and in a coarse cell the top of `surface_samples` by `surface_samples` more (1 reads
    /// none). Returns `None` once `cancelled` says so.
    pub fn build(&self, key: TileKey, edits: &[EditedSection<'_>], samples: u32, surface_samples: u32, cancelled: &dyn Fn() -> bool) -> Option<TileMesh> {
        let started = std::time::Instant::now();
        let source = columns::Source::new(&self.plan, edits, self.half_size, self.height, cancelled);
        let cells = cells::Cells::sample(&source, &self.blocks, key, samples, surface_samples)?;
        let sampled = started.elapsed().as_secs_f64();
        let light = light::Light::spread(&cells, cancelled)?;
        let lit = started.elapsed().as_secs_f64();
        let nodes = quads::mesh(&cells, &light, &self.blocks, cancelled)?;
        let meshed = started.elapsed().as_secs_f64();
        Some(TileMesh { nodes, samples: cells.samples, seconds: [sampled, lit - sampled, meshed - lit], detail_error: cells.detail_error })
    }
}
