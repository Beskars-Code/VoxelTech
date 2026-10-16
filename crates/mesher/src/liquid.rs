//! Liquid surfaces: a liquid block shows a face only where it meets air or a
//! see-through block, never against the ground or more of itself. The game
//! draws these with the liquid material and gives them no collision.

use crate::direction::DIRECTIONS;
use crate::mesh_data::{MeshData, WHOLE_FACE};
use crate::section::Section;

pub(crate) fn mesh_liquid(section: &Section) -> MeshData {
    let mut mesh = MeshData::default();
    for block in section.blocks_inside() {
        let Some(shape) = section.shape(block).filter(|shape| shape.liquid) else { continue };
        for direction in DIRECTIONS {
            let open = section.mesher.shape(section.neighbor(block, direction)).is_none_or(|beyond| !beyond.opaque && !beyond.liquid);
            if !open {
                continue;
            }
            let corner = block.map(|coordinate| (coordinate - 1) as f32);
            let (u_axis, v_axis) = direction.across();
            let plane = corner[direction.axis] + f32::from(u8::from(direction.positive));
            let u = [corner[u_axis], corner[u_axis] + 1.0];
            let v = [corner[v_axis], corner[v_axis] + 1.0];
            mesh.add_quad(direction, plane, [u, v], WHOLE_FACE, shape.face_color(direction), shape.tile(direction));
        }
    }
    mesh
}
