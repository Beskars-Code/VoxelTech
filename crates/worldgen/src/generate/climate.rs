//! Climate and biome anywhere in a world, cheaply: the terrain's shape and the
//! climate maps, without the river map, caves or features. Weather reads it to
//! know how warm, wet and open each place is. Rivers and lakes count as land
//! here, which is close enough for weather.

use content::{Content, Terrain, WorldType};

use super::biomes::{BiomePlan, ClimateSample};
use super::palette::Palette;
use super::terrain::TerrainPlan;

pub struct ClimatePlan {
    seed: u64,
    terrain: TerrainPlan,
    biomes: BiomePlan,
}

/// The climate at one column.
#[derive(Clone, Copy)]
pub struct ClimatePoint {
    /// Index into the world type's `biomes` list.
    pub biome: usize,
    pub climate: ClimateSample,
    /// Ground height in blocks above sea level, negative under the sea.
    pub elevation: f64,
}

impl ClimatePlan {
    pub fn new(content: &Content, world_type: &WorldType, seed: u64, palette: &Palette) -> Result<Self, String> {
        let terrain = match &world_type.terrain {
            Terrain::Realistic(shape) => TerrainPlan::new(shape, world_type.size, palette)?,
        };
        let biomes = BiomePlan::new(&world_type.biomes, &world_type.climate, content, palette)?;
        Ok(Self { seed, terrain, biomes })
    }

    /// The climate at `(x, z)`, in blocks.
    pub fn at(&self, x: f64, z: f64) -> ClimatePoint {
        let elevation = self.terrain.shape(self.seed, x, z).elevation;
        let climate = self.biomes.climate(self.seed, x, z, elevation);
        let biome = self.biomes.pick(self.seed, (x, z), elevation, elevation, elevation < 0.0, climate);
        ClimatePoint { biome, climate, elevation }
    }
}
