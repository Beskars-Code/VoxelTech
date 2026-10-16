//! Turns sections of blocks into triangles for drawing: one quad per visible
//! block face. The material draws the voxels: up close it steps each pixel's
//! view ray through the block's voxels (from the voxel atlas), farther away it
//! fakes the relief from the tile atlas. Meshing is pure and read-only, so any
//! number of sections can be meshed at once on worker threads.

mod atlas;
mod block_shape;
mod details_atlas;
mod direction;
mod flat;
mod greedy;
mod liquid;
mod mesh_data;
mod part;
mod section;
mod voxel_atlas;

use std::collections::HashMap;

use content::{BlockLight, BlockType, Content, Variant};

pub use atlas::{RELIEF_VOXELS, TILE_TEXELS, TileAtlas};
use block_shape::{BlockShape, pack};
pub use details_atlas::{DETAIL_TILE_TEXELS, DetailsAtlas};
pub use greedy::merge_faces;
pub use mesh_data::MeshData;
pub use part::mesh_part;
pub use section::PADDED_SIDE;
use section::Section;
pub use voxel_atlas::VoxelAtlas;

/// A section's meshes. `solid` (opaque blocks) gives collision; `cutout`
/// holds see-through blocks (leaves) for a material that cuts out their gaps;
/// `lit` holds solid blocks that give light (lamps), which gives collision but
/// casts no shadows, or their own faces would hold their light in; `details` holds a shell quad above each visible face of blocks with raised
/// details. Each solid, cutout, lit and details vertex carries its block's open
/// sides in its color's alpha (bit `i` for direction `i`), which flush
/// neighbors blend with it in red, and their tiles in `neighbors`.
pub struct SectionMeshes {
    pub solid: MeshData,
    pub cutout: MeshData,
    pub lit: MeshData,
    pub details: MeshData,
    pub liquid: MeshData,
}

/// Every palette entry's baked shape, indexed by palette number, and the
/// atlas tiles of their faces.
pub struct Mesher {
    shapes: Vec<Option<BlockShape>>,
    atlas: TileAtlas,
    details_atlas: DetailsAtlas,
    voxel_atlas: VoxelAtlas,
}

impl Mesher {
    /// Bakes the shape of every palette entry. Entries whose variant is not in
    /// `content` (removed from the definitions) are drawn as air.
    pub fn new(content: &Content, palette: impl IntoIterator<Item = (u16, String)>) -> Self {
        let variants = variants_by_id(content);
        let mut shapes: Vec<Option<BlockShape>> = Vec::new();
        let mut tile_base = 0;
        let mut detail_tile_base = 0;
        for (number, variant_id) in palette {
            let slot = usize::from(number);
            if shapes.len() <= slot {
                shapes.resize_with(slot + 1, || None);
            }
            if let Some(&(variant, block)) = variants.get(variant_id.as_str()) {
                let shape = BlockShape::new(variant, block, tile_base, detail_tile_base);
                tile_base += 6;
                if shape.details.is_some() {
                    detail_tile_base += 6;
                }
                shapes[slot] = Some(shape);
            }
        }
        let mut in_tile_order: Vec<&BlockShape> = shapes.iter().flatten().collect();
        in_tile_order.sort_by_key(|shape| shape.tile(direction::DIRECTIONS[0]));
        let voxel_atlas = VoxelAtlas::new(&in_tile_order);
        let details_atlas = DetailsAtlas::new(&in_tile_order);
        let atlas = TileAtlas::new(in_tile_order.into_iter());
        Self { shapes, atlas, details_atlas, voxel_atlas }
    }

    pub fn atlas(&self) -> &TileAtlas {
        &self.atlas
    }

    pub fn details_atlas(&self) -> &DetailsAtlas {
        &self.details_atlas
    }

    pub fn voxel_atlas(&self) -> &VoxelAtlas {
        &self.voxel_atlas
    }

    /// The average color seen looking down on a palette entry, or `None` for air.
    pub fn top_color(&self, number: u16) -> Option<[u8; 3]> {
        self.shape(number).map(|shape| unpack(shape.face_color(direction::DIRECTIONS[2])))
    }

    /// The average color seen from the side (east) of a palette entry, or `None` for air.
    pub fn side_color(&self, number: u16) -> Option<[u8; 3]> {
        self.shape(number).map(|shape| unpack(shape.face_color(direction::DIRECTIONS[0])))
    }

    /// Meshes one section from its palette numbers plus a one-block border
    /// taken from its six neighbors (`PADDED_SIDE` cubed, x fastest, then z,
    /// then y; 0 where a neighbor is missing).
    pub fn mesh(&self, padded_blocks: &[u16]) -> SectionMeshes {
        assert_eq!(padded_blocks.len(), PADDED_SIDE.pow(3), "a padded section has 17 by 17 by 17 blocks");
        let section = Section { mesher: self, blocks: padded_blocks };
        let flat = flat::mesh_flat(&section);
        SectionMeshes { solid: flat.solid, cutout: flat.cutout, lit: flat.lit, details: flat.details, liquid: liquid::mesh_liquid(&section) }
    }

    /// A plant's voxel mesh (grass, flowers), centered on its block's bottom face:
    /// x and z from -0.5 to 0.5, y from 0 to 1, in blocks. `None` for other blocks.
    pub fn plant_mesh(&self, number: u16) -> Option<MeshData> {
        let shape = self.shape(number)?;
        let mut mesh = part::mesh_part(shape.plant.as_ref()?, [-0.5, 0.0, -0.5]);
        if shape.light.is_some() {
            // A lit model's vertex alpha says which voxels glow (255) and which do not (0).
            for color in &mut mesh.colors {
                color[3] = if shape.glows(pack([color[0], color[1], color[2]])) { 255 } else { 0 };
            }
        }
        Some(mesh)
    }

    /// The light a palette entry gives off, or `None` for one that gives none (and for air).
    pub fn light(&self, number: u16) -> Option<&BlockLight> {
        self.shape(number)?.light.as_ref()
    }

    /// Whether a palette entry is a liquid (water), for telling when the camera is under it.
    pub fn is_liquid(&self, number: u16) -> bool {
        self.shape(number).is_some_and(|shape| shape.liquid)
    }

    fn shape(&self, number: u16) -> Option<&BlockShape> {
        self.shapes.get(usize::from(number)).and_then(Option::as_ref)
    }
}

/// Every variant in `content` with its block, by variant ID.
fn variants_by_id(content: &Content) -> HashMap<&str, (&Variant, &BlockType)> {
    let mut variants = HashMap::new();
    for block in content.blocks() {
        for variant in &block.variants {
            variants.insert(variant.id.as_str(), (variant, block));
        }
    }
    variants
}

fn unpack(color: block_shape::Packed) -> [u8; 3] {
    [(color >> 16) as u8, (color >> 8) as u8, color as u8]
}
