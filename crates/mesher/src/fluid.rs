//! Fluid surfaces: a fluid cell shows a face where it meets air, a see-through block or another fluid,
//! never against the ground or more of itself. Its top stands at its state's height, and each corner at
//! the average height of the cells around it, so flowing fluid slopes down smoothly from its source.
//! See-through fluids (water) go in the liquid mesh, for the water material; the others (lava) are drawn
//! as terrain faces, glowing like a lamp when they give light.

mod surface;

pub use surface::{FluidSurfaceCell, fluid_corner_heights, fluid_padded_edge};

use crate::block_shape::BlockShape;
use crate::direction::{DIRECTIONS, Direction};
use crate::flat::FlatMeshes;
use crate::mesh_data::{MeshData, WHOLE_FACE};
use crate::section::{BlockPosition, Section};

/// Meshes every fluid cell of the section: see-through ones into the returned liquid mesh, the others
/// into the flat meshes.
pub(crate) fn mesh_fluids(section: &Section, flat: &mut FlatMeshes) -> MeshData {
    let mut liquid = MeshData::default();
    for block in section.blocks_inside() {
        let Some((shape, fluid)) = section.shape(block).and_then(|shape| Some((shape, shape.fluid?))) else { continue };
        let heights = corner_heights(section, block, shape);
        let open = DIRECTIONS.iter().enumerate().fold(0u8, |bits, (index, &direction)| {
            bits | (u8::from(!section.hides(section.neighbor(block, direction))) << index)
        });
        for direction in DIRECTIONS.into_iter().filter(|&direction| shows_face(section, block, shape, direction)) {
            let mesh = match (fluid.see_through, shape.light.is_some()) {
                (true, _) => &mut liquid,
                (false, true) => &mut flat.lit,
                (false, false) => &mut flat.solid,
            };
            add_face(mesh, block, shape, direction, heights);
            if !fluid.see_through {
                mesh.mark_last_quad(open, 0, false, [-1.0; 4]);
            }
        }
    }
    liquid
}

/// Whether the cell shows its face looking along `direction`: not against an opaque block or more of
/// the same fluid, and its top only when no more of it lies above.
fn shows_face(section: &Section, block: BlockPosition, shape: &BlockShape, direction: Direction) -> bool {
    let beyond = section.shape(section.neighbor_position(block, direction));
    beyond.is_none_or(|beyond| !beyond.opaque && !beyond.same_block(shape))
}

/// One face of the cell, its top edge lowered to the heights of its top corners.
fn add_face(mesh: &mut MeshData, block: BlockPosition, shape: &BlockShape, direction: Direction, heights: [[f32; 2]; 2]) {
    let corner = block.map(|coordinate| (coordinate - 1) as f32);
    let (u_axis, v_axis) = direction.across();
    let plane = corner[direction.axis] + f32::from(u8::from(direction.positive));
    let u = [corner[u_axis], corner[u_axis] + 1.0];
    let v = [corner[v_axis], corner[v_axis] + 1.0];
    let first = mesh.positions.len();
    mesh.add_quad(direction, plane, [u, v], WHOLE_FACE, shape.face_color(direction), shape.tile(direction));
    let top = corner[1] + 1.0;
    for vertex in first..first + 4 {
        let position = &mut mesh.positions[vertex];
        if position[1] != top {
            continue;
        }
        let height = heights[(position[0] - corner[0]) as usize][(position[2] - corner[2]) as usize];
        position[1] = corner[1] + height;
        // Sides crop their texture to the fluid's height: y runs along u on x faces, along v on z faces.
        match direction.axis {
            0 => mesh.uvs[vertex][0] = height,
            2 => mesh.uvs[vertex][1] = height,
            _ => {}
        }
    }
    if direction.axis == 1 && direction.positive {
        mesh.normals[first..first + 4].fill(slope_normal(heights));
    }
}

/// The heights of the cell's four top corners, by x then z (0 west or north, 1 east or south), in
/// blocks from its bottom.
fn corner_heights(section: &Section, block: BlockPosition, shape: &BlockShape) -> [[f32; 2]; 2] {
    fluid_corner_heights(block, |cell| match section.shape(cell) {
        Some(other) if other.same_block(shape) => other.fluid.map_or(FluidSurfaceCell::Other, |fluid| FluidSurfaceCell::Same(fluid.state)),
        Some(_) => FluidSurfaceCell::Other,
        None => FluidSurfaceCell::Air,
    })
}

/// The normal of a top whose corners stand at `heights`, leaning away from its high side.
fn slope_normal(heights: [[f32; 2]; 2]) -> [f32; 3] {
    let along_x = (heights[1][0] + heights[1][1] - heights[0][0] - heights[0][1]) / 2.0;
    let along_z = (heights[0][1] + heights[1][1] - heights[0][0] - heights[1][0]) / 2.0;
    let length = (along_x * along_x + 1.0 + along_z * along_z).sqrt();
    [-along_x / length, 1.0 / length, -along_z / length]
}
