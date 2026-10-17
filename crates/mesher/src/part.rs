//! A creature part as real voxel geometry: every voxel face that touches
//! empty space, merged into rectangles of one color (in the vertex colors).
//! A person is a few thousand triangles, so no atlas or relief is needed.

use content::{Glow, VOXELS_PER_SIDE, VoxelModel};

use crate::block_shape::{Packed, pack};
use crate::direction::{DIRECTIONS, Direction};
use crate::greedy::merge_faces;
use crate::mesh_data::{MeshData, WHOLE_FACE};

const VOXEL: f32 = 1.0 / VOXELS_PER_SIDE as f32;

/// A creature's part: `mesh_part`, with vertex alpha 255 minus how brightly
/// each voxel glows (its color's `glow` strength), so 255 where nothing glows.
pub fn mesh_creature_part(model: &VoxelModel, origin: [f32; 3], glow: &[Glow]) -> MeshData {
    let mut mesh = mesh_part(model, origin);
    if !glow.is_empty() {
        for color in &mut mesh.colors {
            let shines = glow.iter().filter(|glow| glow.color == [color[0], color[1], color[2]]);
            color[3] = 255 - shines.map(|glow| (glow.strength * 255.0).round() as u8).max().unwrap_or(0);
        }
    }
    mesh
}

/// Meshes a baked part. `origin` is where the part's corner voxel starts, in
/// blocks, so the mesh can be placed relative to the part's joint.
pub fn mesh_part(model: &VoxelModel, origin: [f32; 3]) -> MeshData {
    let size = model.size();
    let mut mesh = MeshData::default();
    for direction in DIRECTIONS {
        let (u_axis, v_axis) = direction.across();
        let (width, height) = (size[u_axis], size[v_axis]);
        for layer in 0..size[direction.axis] {
            let mut mask = face_mask(model, direction, layer);
            merge_faces(&mut mask, width, height, |u, v, run, rows, color| {
                let along = if direction.positive { layer + 1 } else { layer };
                let plane = origin[direction.axis] + along as f32 * VOXEL;
                let span = |start: f32, from: usize, count: usize| [start + from as f32 * VOXEL, start + (from + count) as f32 * VOXEL];
                mesh.add_quad(direction, plane, [span(origin[u_axis], u, run), span(origin[v_axis], v, rows)], WHOLE_FACE, color, 0);
            });
        }
    }
    mesh
}

/// The visible faces in one layer facing `direction`: a voxel's color where
/// the next voxel that way is empty or outside the part.
fn face_mask(model: &VoxelModel, direction: Direction, layer: usize) -> Vec<Packed> {
    let size = model.size();
    let (u_axis, v_axis) = direction.across();
    let mut mask = vec![0; size[u_axis] * size[v_axis]];
    let next_layer = if direction.positive { layer.checked_add(1) } else { layer.checked_sub(1) };
    for v in 0..size[v_axis] {
        for u in 0..size[u_axis] {
            let at = |along: usize| {
                let mut voxel = [0; 3];
                voxel[direction.axis] = along;
                voxel[u_axis] = u;
                voxel[v_axis] = v;
                model.color_at(voxel[0], voxel[1], voxel[2])
            };
            let Some(color) = at(layer) else { continue };
            if next_layer.and_then(at).is_none() {
                mask[u + size[u_axis] * v] = pack(color);
            }
        }
    }
    mask
}
