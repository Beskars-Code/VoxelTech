//! Flat faces: one quad per visible block face, textured from its tile in the
//! atlas. See-through blocks (leaves) go in their own mesh, for a material that
//! cuts out their gaps, and so do solid blocks that give light (lamps), for a
//! mesh that casts no shadows so their own light gets out. Blocks with details also get a closed volume over each
//! visible face, where the details material draws them: a shell quad a little above the face, and a skirt down to
//! the face along each edge the block is open past. Each face knows the faces flush beside it, so textures can
//! blend across the edge.

use content::DETAIL_VOXELS;

use crate::block_shape::{BlockShape, Packed};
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
        let connections = section.connections(block, shape);
        for direction in DIRECTIONS.into_iter().filter(|&direction| open & (1 << direction.index()) != 0) {
            add_face(&mut meshes, section, (block, shape), direction, open, connections);
        }
    }
    meshes
}

/// One visible face: its flat quad (solid, cutout or lit), and its details shell when the block has details.
fn add_face(meshes: &mut FlatMeshes, section: &Section, (block, shape): (BlockPosition, &BlockShape), direction: Direction, open: u8, connections: u8) {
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
    if shape.is_see_through() {
        mesh.set_last_quad_connections(shape.connection_depth, connections);
    }
    if let Some(tile) = shape.detail_tile(direction) {
        let color = shape.face_color(direction);
        let face = DetailsFace { direction, plane, span: [u, v], open, blends, beside: tiles(BlockShape::detail_tile), color, tile };
        add_details(&mut meshes.details, &face);
    }
}

/// A face, as its details volume needs it: where it lies, its block's open sides, its flush neighbors and its tile.
struct DetailsFace {
    direction: Direction,
    plane: f32,
    span: [[f32; 2]; 2],
    open: u8,
    blends: u8,
    beside: [f32; 4],
    color: Packed,
    tile: u32,
}

/// A face's details volume, closed wherever a ray can come in: the shell quad `SHELL` above the face, and along each
/// edge its block is open past a skirt from the face up to the shell, so a ray coming in low from the side (a block
/// standing alone, a ledge seen from below its top) reaches the details too. Covered edges need none: a flush
/// neighbor's volume goes on there, or a block stands in the way. Skirts shade as part of the face (its normal, texture
/// axes and coordinates), and every vertex says in its color's blue how deep in the volume it lies (0 on the shell,
/// 255 on the face), where the material starts the ray's walk down to the face.
fn add_details(details: &mut MeshData, face: &DetailsFace) {
    let &DetailsFace { direction, plane, span, open, blends, beside, color, tile } = face;
    let outward = if direction.positive { SHELL } else { -SHELL };
    let shell = details.positions.len();
    details.add_quad(direction, plane + outward, span, WHOLE_FACE, color, tile);
    details.mark_last_quad(open, blends, false, beside);
    details.set_last_quad_depth(0);
    for edge in DIRECTIONS.into_iter().filter(|edge| edge.axis != direction.axis && open & (1 << edge.index()) != 0) {
        details.add_skirt(shell, direction.axis, edge, -outward);
    }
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
