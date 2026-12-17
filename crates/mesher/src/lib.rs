//! Turns sections of blocks into triangles for drawing: one quad per visible
//! block face. The material draws the voxels: up close it steps each pixel's
//! view ray through the block's voxels (from the voxel atlas), farther away it
//! fakes the relief from the tile atlas. Meshing is pure and read-only, so any
//! number of sections can be meshed at once on worker threads.

mod atlases;
mod block_shape;
mod coarse;

mod direction;
mod flat;
mod fluid;
mod greedy;
mod light;
mod mesh_data;
mod part;
mod rotation;
mod section;

use std::collections::HashMap;

use content::{BlockLight, BlockType, Content, Facing, FluidState, VOXELS_PER_SIDE, Variant, VoxelModel};

pub use atlases::{RELIEF_VOXELS, TILE_TEXELS, TileAtlas};
pub use coarse::{CoarseClass, CoarseFace};
pub use fluid::{FluidSurfaceCell, fluid_corner_heights, fluid_padded_edge};
use block_shape::{BlockShape, pack};
pub use atlases::{DETAIL_ALPHA_PER_VOXEL, DETAIL_TILE_TEXELS, DetailsAtlas};
pub use greedy::merge_faces;
pub use light::{LightBlock, LightKind};
pub use mesh_data::MeshData;
pub use part::{mesh_creature_part, mesh_part};
pub use section::PADDED_SIDE;
use section::Section;
use rotation::AxisRotation;
pub use atlases::VoxelAtlas;

/// A section's meshes. `solid` (opaque blocks) gives collision; `cutout`
/// holds see-through blocks (leaves) for a material that cuts out their gaps;
/// `lit` holds solid blocks that give light (lamps), which gives collision but
/// casts no shadows, or their own faces would hold their light in (a fluid drawn as terrain, lava, goes in `solid` or
/// `lit` too); `liquid` holds see-through fluids' surfaces (water), for the water material; `details` holds a closed volume over each visible face of blocks with
/// raised details (a shell quad above the face, and a skirt down to it along each open edge). Each solid, cutout, lit and details vertex carries its block's open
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
    oriented: HashMap<(u16, AxisRotation), BlockShape>,
    atlas: TileAtlas,
    details_atlas: DetailsAtlas,
    voxel_atlas: VoxelAtlas,
    coarse: coarse::Profiles,
}

impl Mesher {
    /// Bakes the shape of every palette entry. Entries whose variant is not in
    /// `content` (removed from the definitions) are drawn as air.
    pub fn new(content: &Content, palette: impl IntoIterator<Item = (u16, String)>) -> Result<Self, String> {
        let variants = variants_by_id(content);
        let mut shapes: Vec<Option<BlockShape>> = Vec::new();
        let mut oriented = HashMap::new();
        let mut tile_base = 0;
        let mut detail_tile_base = 0;
        let mut bake = |variant: &Variant, block: &BlockType, rotation| {
            let shape = BlockShape::new(variant, block, tile_base, detail_tile_base, rotation);
            tile_base += 6;
            detail_tile_base += 6 * u32::from(shape.details.is_some());
            shape
        };
        for (number, variant_id) in palette {
            let slot = usize::from(number);
            if shapes.len() <= slot {
                shapes.resize_with(slot + 1, || None);
            }
            if let Some(&(variant, block)) = variants.get(variant_id.as_str()) {
                shapes[slot] = Some(bake(variant, block, AxisRotation::Upright));
                for &rotation in AxisRotation::extra_for(block.rotation) {
                    oriented.insert((number, rotation), bake(variant, block, rotation));
                }
            }
        }
        let mut in_tile_order: Vec<&BlockShape> = shapes.iter().flatten().chain(oriented.values()).collect();
        in_tile_order.sort_by_key(|shape| shape.tile(direction::DIRECTIONS[0]));
        let (coarse, coarse_tiles) = coarse::Profiles::new(&shapes, tile_base)?;
        let voxel_atlas = VoxelAtlas::new(&in_tile_order);
        let details_atlas = DetailsAtlas::new(&in_tile_order);
        let atlas = TileAtlas::new(in_tile_order.into_iter(), &coarse_tiles);
        Ok(Self { shapes, oriented, atlas, details_atlas, voxel_atlas, coarse })
    }

    /// A packed-axis face (-X,+X,-Y,+Y,-Z,+Z). Models use their oriented part's coverage projection;
    /// opaque terrain and liquids reuse their existing tiles. Raised detail shells stay near-only.
    /// Standing models use their canonical turn; per-position random plant turns are not included.
    pub fn coarse_face(&self, number: u16, part: u16, facing: Facing, face: u8) -> Option<CoarseFace> {
        let direction = coarse::direction(face)?;
        let shape = self.oriented_shape(number, facing)?;
        shape.footprint.offset(part, facing)?;
        if shape.plant.is_some() || shape.is_see_through() {
            return self.coarse.face(number, part, facing, face, shape.plant.is_some());
        }
        let class = if shape.liquid { CoarseClass::Liquid } else { CoarseClass::Opaque };
        Some(CoarseFace {
            tile: u16::try_from(shape.tile(direction)).expect("atlas tile limit checked at construction"),
            class,
            occludes: shape.opaque && !shape.liquid,
            glow: 0,
        })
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
        self.top_color_facing(number, Facing::Up)
    }

    pub fn top_color_facing(&self, number: u16, facing: Facing) -> Option<[u8; 3]> {
        self.oriented_shape(number, facing).map(|shape| unpack(shape.face_color(direction::DIRECTIONS[2])))
    }

    /// The average color seen from the side (east) of a palette entry, or `None` for air.
    pub fn side_color(&self, number: u16) -> Option<[u8; 3]> {
        self.shape(number).map(|shape| unpack(shape.face_color(direction::DIRECTIONS[0])))
    }

    /// Meshes one section from its palette numbers plus a one-block border
    /// taken from its six neighbors (`PADDED_SIDE` cubed, x fastest, then z,
    /// then y; 0 where a neighbor is missing).
    pub fn mesh(&self, padded_blocks: &[u16]) -> SectionMeshes {
        self.mesh_with_facings(padded_blocks, &[])
    }

    /// Meshes oriented cells. Facings are a dense padded array in the same order as the blocks,
    /// or empty for an upright section.
    pub fn mesh_with_facings(&self, padded_blocks: &[u16], padded_facings: &[u8]) -> SectionMeshes {
        assert_eq!(padded_blocks.len(), PADDED_SIDE.pow(3), "a padded section has 17 by 17 by 17 blocks");
        assert!(padded_facings.is_empty() || padded_facings.len() == padded_blocks.len(), "facings match the padded blocks");
        let section = Section { mesher: self, blocks: padded_blocks, facings: padded_facings };
        let mut flat = flat::mesh_flat(&section);
        let liquid = fluid::mesh_fluids(&section, &mut flat);
        SectionMeshes { solid: flat.solid, cutout: flat.cutout, lit: flat.lit, details: flat.details, liquid }
    }

    fn oriented_shape(&self, number: u16, facing: Facing) -> Option<&BlockShape> {
        self.oriented.get(&(number, AxisRotation::from_facing(facing))).or_else(|| self.shape(number))
    }

    /// A plant's voxel mesh (grass, flowers), centered on its block's bottom face:
    /// x and z from -0.5 to 0.5, y from 0 to 1, in blocks, and on past them over every other
    /// cell of a block taking several (a tall torch up to 2). `None` for other blocks.
    pub fn plant_mesh(&self, number: u16) -> Option<MeshData> {
        let shape = self.shape(number)?;
        Some(model_mesh(shape, &shape.plant.as_ref()?.model))
    }

    /// A plant's voxel mesh on a wall (a wall torch), placed like `plant_mesh` and drawn hanging on a
    /// south wall, facing north. `None` for blocks without one.
    pub fn wall_mesh(&self, number: u16) -> Option<MeshData> {
        let shape = self.shape(number)?;
        Some(model_mesh(shape, &shape.wall.as_ref()?.model))
    }

    /// Whether a ray from `origin` (blocks from the block's lowest corner: x east, y up, z south) along `direction`
    /// hits the block of a palette entry facing `facing`: anywhere in its cube for a full block, only on one of its
    /// voxels for a plant (a torch's stick, not the air beside it). A plant facing up is drawn turned `turns` quarter
    /// turns from north (a meadow's random turn); one facing a side is turned to it.
    pub fn aim_hits(&self, number: u16, facing: Facing, turns: u8, origin: [f32; 3], direction: [f32; 3]) -> bool {
        let Some(form) = self.shape(number).and_then(|shape| shape.plant_model(facing)) else { return true };
        let turn = drawn_turn(facing, turns);
        let side = VOXELS_PER_SIDE as f32;
        let [x, y, z] = turn.unturn([origin[0] - 0.5, origin[1], origin[2] - 0.5]);
        form.model.hit_by([(x + 0.5) * side, y * side, (z + 0.5) * side], turn.unturn(direction))
    }

    /// The box around what can be aimed at in the block of a palette entry (as `aim_hits` takes it), as its lowest
    /// and highest corners in blocks from the block's lowest corner: the whole cube for a full block, the box its
    /// voxels fill for a plant.
    pub fn aim_box(&self, number: u16, facing: Facing, turns: u8) -> ([f32; 3], [f32; 3]) {
        let form = self.shape(number).and_then(|shape| shape.plant_model(facing));
        let Some((low, high)) = form.and_then(|form| form.bounds) else { return ([0.0; 3], [1.0; 3]) };
        let side = VOXELS_PER_SIDE as f32;
        let corners = [low.map(|voxel| voxel as f32 / side), high.map(|voxel| (voxel + 1) as f32 / side)];
        let [a, b] = corners.map(|corner| drawn_turn(facing, turns).place(corner, [0.0; 3]));
        (std::array::from_fn(|axis| a[axis].min(b[axis])), std::array::from_fn(|axis| a[axis].max(b[axis])))
    }

    /// Where part `part` of the block of a palette entry facing `facing` is from its first part, in blocks (x east, y
    /// up, z south); `None` for a part it does not have, and for air.
    pub fn part_offset(&self, number: u16, facing: Facing, part: u16) -> Option<[i64; 3]> {
        self.shape(number)?.footprint.offset(part, facing)
    }

    /// How many cells the block of a palette entry takes: 1 for most, and for air.
    pub fn parts(&self, number: u16) -> u16 {
        self.shape(number).map_or(1, |shape| shape.footprint.parts())
    }

    /// The light a palette entry gives off, or `None` for one that gives none (and for air).
    pub fn light(&self, number: u16) -> Option<&BlockLight> {
        self.shape(number)?.light.as_ref()
    }

    /// How every palette number takes part in the voxel lighting, indexed by palette number (numbers without a block
    /// are clear, like air).
    pub fn light_blocks(&self) -> Vec<LightBlock> {
        self.shapes.iter().map(|shape| shape.as_ref().map_or_else(LightBlock::default, LightBlock::of)).collect()
    }

    /// Whether some of a palette entry's colors glow (a lamp, lava): its tiles hold the glow in their alpha.
    pub fn glows(&self, number: u16) -> bool {
        self.shape(number).is_some_and(BlockShape::glows)
    }

    /// Whether a palette entry is a fluid (water or lava).
    pub fn is_liquid(&self, number: u16) -> bool {
        self.shape(number).is_some_and(|shape| shape.liquid)
    }

    pub fn fluid_state(&self, number: u16) -> Option<FluidState> {
        self.shape(number)?.fluid.map(|fluid| fluid.state)
    }

    pub fn fluid_see_through(&self, number: u16) -> bool {
        self.shape(number).and_then(|shape| shape.fluid).is_some_and(|fluid| fluid.see_through)
    }

    pub fn same_block(&self, number: u16, other: u16) -> bool {
        self.shape(number).zip(self.shape(other)).is_some_and(|(a, b)| a.same_block(b))
    }

    /// Whether a palette entry is a see-through terrain block (leaves), drawn cut out: light from the sky passes it.
    pub fn is_see_through(&self, number: u16) -> bool {
        self.shape(number).is_some_and(BlockShape::is_see_through)
    }

    pub fn random_rotation(&self, number: u16) -> bool {
        self.shape(number).is_some_and(|shape| shape.random_rotation)
    }

    pub fn blends_with(&self, number: u16, other: u16) -> bool {
        self.shape(number).zip(self.shape(other)).is_some_and(|(a, b)| a.blends_with(b))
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

/// The side a plant's model, drawn facing north, faces as the game draws it: its facing on a side, otherwise turned
/// `turns` quarter turns (east is one).
fn drawn_turn(facing: Facing, turns: u8) -> Facing {
    if facing.is_side() { facing } else { Facing::SIDES[usize::from(turns % 4)] }
}

/// One of a plant's models as a mesh centered on its block's bottom face. A lit model's vertex alpha says
/// which voxels glow (255, its light's glow colors) and which do not (0). Each vertex's uv says how its voxel takes
/// light: its surface's roughness, then its specular.
fn model_mesh(shape: &BlockShape, model: &VoxelModel) -> MeshData {
    let mut mesh = part::mesh_part(model, [-0.5, 0.0, -0.5]);
    for (color, uv) in mesh.colors.iter_mut().zip(&mut mesh.uvs) {
        let voxel = pack([color[0], color[1], color[2]]);
        let surface = shape.surface(voxel);
        *uv = [surface.roughness, surface.specular];
        if shape.light.is_some() {
            color[3] = shape.glow(voxel);
        }
    }
    mesh
}

fn unpack(color: block_shape::Packed) -> [u8; 3] {
    [(color >> 16) as u8, (color >> 8) as u8, color as u8]
}
