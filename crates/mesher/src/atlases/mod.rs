mod atlas;
mod details_atlas;
mod voxel_atlas;

pub use atlas::{RELIEF_VOXELS, TILE_TEXELS, TileAtlas};
pub(crate) use atlas::face_texel;
pub use details_atlas::{DETAIL_ALPHA_PER_VOXEL, DETAIL_TILE_TEXELS, DetailsAtlas};
pub use voxel_atlas::VoxelAtlas;

/// A random value from 0 to 1 that is always the same for the same numbers (a voxel's place and color), for how far
/// that voxel's surface strays from its block's (`Surface::varied`).
fn pick(numbers: [u32; 4]) -> f32 {
    (content::stable_hash(numbers.into_iter().flat_map(u32::to_le_bytes)) >> 40) as f32 / (1u64 << 24) as f32
}
