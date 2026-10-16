//! Flat faces: one quad per visible block face, textured from its tile in the
//! atlas. See-through blocks (leaves) go in their own mesh, for a material that
//! cuts out their gaps, and so do solid blocks that give light (lamps), for a
//! mesh that casts no shadows so their own light gets out. Blocks with details also get a shell quad a little
//! above each visible face, where the details material draws them. Each face
//! knows the faces flush beside it, so textures can blend across the edge.

use content::DETAIL_VOXELS;

use crate::block_shape::BlockShape;
use crate::direction::{DIRECTIONS, Direction};
use crate::mesh_data::{MeshData, WHOLE_FACE};
use crate::section::{BlockPosition, Section};

/// How far the details shell sits above a face, in blocks.
const SHELL: f32 = DETAIL_VOXELS as f32 / content::VOXELS_PER_SIDE as f32;

/// A section's flat meshes.
#[derive(Default)]
pub(crate) struct FlatMeshes {
    pub solid: MeshData,
    pub cutout: MeshData,
    pub lit: MeshData,
    pub details: MeshData,
}

pub(crate) fn mesh_flat(section: &Section) -> FlatMeshes {
    let mut meshes = FlatMeshes::default();
    for block in section.blocks_inside() {
        let Some(shape) = section.shape(block).filter(|shape| shape.is_terrain()) else { continue };
        let open = DIRECTIONS.iter().enumerate().fold(0u8, |bits, (index, &direction)| {
            bits | (u8::from(!section.hides(section.neighbor(block, direction))) << index)
        });
        for direction in DIRECTIONS.into_iter().filter(|&direction| open & (1 << direction.index()) != 0) {
            add_face(&mut meshes, section, (block, shape), direction, open);
        }
    }
    meshes
}

/// One visible face: its flat quad (solid, cutout or lit), and its details shell when the block has details.
fn add_face(meshes: &mut FlatMeshes, section: &Section, (block, shape): (BlockPosition, &BlockShape), direction: Direction, open: u8) {
    let corner = block.map(|coordinate| (coordinate - 1) as f32);
    let (u_axis, v_axis) = direction.across();
    let plane = corner[direction.axis] + f32::from(u8::from(direction.positive));
    let u = [corner[u_axis], corner[u_axis] + 1.0];
    let v = [corner[v_axis], corner[v_axis] + 1.0];
    let (beside, blends) = flush_neighbors(section, block, shape, direction);
    // Each neighbor's tile in an atlas, or -1 where none continues the surface.
    let tiles = |tile: fn(&BlockShape, Direction) -> Option<u32>| {
        beside.map(|other| other.and_then(|other| tile(other, direction)).map_or(-1.0, |tile| tile as f32))
    };
    let mesh = if shape.is_see_through() {
        &mut meshes.cutout
    } else if shape.light.is_some() {
        &mut meshes.lit
    } else {
        &mut meshes.solid
    };
    mesh.add_quad(direction, plane, [u, v], WHOLE_FACE, shape.face_color(direction), shape.tile(direction));
    // Like a block turned around its vertical axis: only the top and bottom turn, sides keep their way up.
    let turns = shape.random_rotation && direction.axis == 1;
    mesh.mark_last_quad(open, blends, turns, tiles(|other, direction| Some(other.tile(direction))));
    if let Some(detail_tile) = shape.detail_tile(direction) {
        let outward = if direction.positive { SHELL } else { -SHELL };
        let ((shell_u, texture_u), (shell_v, texture_v)) = (shell_span(u, u_axis, open), shell_span(v, v_axis, open));
        meshes.details.add_quad(direction, plane + outward, [shell_u, shell_v], [texture_u, texture_v], shape.face_color(direction), detail_tile);
        meshes.details.mark_last_quad(open, blends, false, tiles(BlockShape::detail_tile));
    }
}

/// A details shell's span along one axis of its face (the face spans `span` on
/// `axis`), and its texture coordinates there. Past an outer edge (the block
/// open on that side) the shell reaches on by its height, so it meets the shell
/// of the face around the corner; a covered side keeps it within the face.
fn shell_span(span: [f32; 2], axis: usize, open: u8) -> ([f32; 2], [f32; 2]) {
    let [low, high] = [false, true].map(|positive| if open & (1 << Direction { axis, positive }.index()) != 0 { SHELL } else { 0.0 });
    ([span[0] - low, span[1] + high], [-low, 1.0 + high])
}

/// The blocks whose faces lie flush beside a block's face past its +u, -u, +v
/// and -v edges (a solid terrain block there showing the same side, else
/// none), and a bit for each of them whose texture blends with this block's.
fn flush_neighbors<'a>(section: &'a Section, block: BlockPosition, shape: &BlockShape, direction: Direction) -> ([Option<&'a BlockShape>; 4], u8) {
    let (u_axis, v_axis) = direction.across();
    let mut beside = [None; 4];
    let mut blends = 0;
    for (index, (axis, step)) in [(u_axis, 1), (u_axis, -1), (v_axis, 1), (v_axis, -1)].into_iter().enumerate() {
        let mut position = block;
        position[axis] += step;
        let Some(other) = section.shape(position).filter(|other| other.opaque && other.is_terrain()) else { continue };
        if section.hides(section.neighbor(position, direction)) {
            continue;
        }
        beside[index] = Some(other);
        blends |= u8::from(shape.blends_with(other)) << index;
    }
    (beside, blends)
}
