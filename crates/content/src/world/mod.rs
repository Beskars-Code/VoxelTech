//! World definitions: world types (`definitions/worlds/`) and the biomes
//! (`definitions/biomes/`), landforms (`definitions/landforms/`), ore veins
//! (`definitions/veins/`) and features (`definitions/features/`: trees, rocks,
//! bushes) they use. Each file is checked against the blocks, veins, features,
//! landforms and biomes loaded before it.

mod biome;
pub(crate) mod check;
mod feature;
mod landform;
mod sky;
mod vein;
mod world_type;

pub(crate) use biome::parse_biome;
pub use biome::{Biome, BiomePlace, CoverPlace, FeatureLayer, GroundCover, Relief, Strata, SurfacePatch};
pub(crate) use feature::parse_feature;
pub use feature::{BoulderShape, BushShape, Crown, FallenLogShape, Feature, PoolShape, Shape, SpireShape, TreeShape};
pub(crate) use landform::parse_landform;
pub use landform::{
    ATOLL_REEF, AtollShape, CanyonShape, DuneShape, FjordShape, Landform, LandformClimate, LandformShape, Region, RegionPlace, SeaCliffShape,
    SinkholeShape, SpireFieldShape, TerraceShape, VolcanoLava, VolcanoShape,
};
pub use sky::{Moon, WorldSky};
pub(crate) use vein::parse_vein;
pub use vein::Vein;
pub(crate) use world_type::parse_world_type;
pub use world_type::{Caves, Climate, Outcrops, Ravines, Physics, Realistic, SECTION_BLOCKS, Terrain, VeinPlacement, WorldType};
