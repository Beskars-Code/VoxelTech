use crate::block_shape::Packed;
use crate::direction::Direction;

/// Triangles ready for the GPU. Positions are in blocks, relative to the
/// section's corner, with `x` east, `y` up and `z` south. Each triangle winds
/// counter-clockwise seen from the side its normal points to.
#[derive(Default)]
pub struct MeshData {
    pub positions: Vec<[f32; 3]>,
    pub normals: Vec<[f32; 3]>,
    /// The direction texture `u` grows along the face.
    pub tangents: Vec<[f32; 3]>,
    /// The direction texture `v` grows along the face.
    pub bitangents: Vec<[f32; 3]>,
    /// Position across the face, 0 to 1 on each axis (a little past where a
    /// details shell reaches past its face's edge).
    pub uvs: Vec<[f32; 2]>,
    /// The face's tile in the tile atlas.
    pub tiles: Vec<u32>,
    /// Red, green, blue, alpha.
    pub colors: Vec<[u8; 4]>,
    /// The atlas tiles of the faces flush beside this one, past its +u, -u, +v
    /// and -v edges, or -1 where none continues the surface.
    pub neighbors: Vec<[f32; 4]>,
    pub indices: Vec<u32>,
}

/// Texture coordinates over a whole face: 0 to 1 on each axis.
pub(crate) const WHOLE_FACE: [[f32; 2]; 2] = [[0.0, 1.0]; 2];

impl MeshData {
    /// Adds a rectangle facing `direction` in the plane `axis = plane`, spanning
    /// `[u, v]` across it, its texture coordinates running over `texture` (the
    /// range along u, then along v).
    pub(crate) fn add_quad(&mut self, direction: Direction, plane: f32, [u, v]: [[f32; 2]; 2], texture: [[f32; 2]; 2], color: Packed, tile: u32) {
        let (u_axis, v_axis) = direction.across();
        let mut corners = [(0, 0), (1, 0), (1, 1), (0, 1)];
        if !direction.positive {
            corners.reverse();
        }
        let base = self.positions.len() as u32;
        let rgba = [(color >> 16) as u8, (color >> 8) as u8, color as u8, 255];
        for (corner_u, corner_v) in corners {
            let mut position = [0.0; 3];
            position[direction.axis] = plane;
            position[u_axis] = u[corner_u];
            position[v_axis] = v[corner_v];
            self.positions.push(position);
            self.normals.push(direction.normal());
            self.tangents.push(unit(u_axis));
            self.bitangents.push(unit(v_axis));
            self.uvs.push([texture[0][corner_u], texture[1][corner_v]]);
            self.tiles.push(tile);
            self.colors.push(rgba);
            self.neighbors.push([-1.0; 4]);
        }
        self.indices.extend([base, base + 1, base + 2, base, base + 2, base + 3]);
    }
}

impl MeshData {
    /// Marks the quad just added: its block's open sides in the color alpha,
    /// which neighbors blend with it in the color red (bit `i` for neighbor
    /// `i`), whether its texture turns at random in the color green (255 or 0),
    /// and the tiles of the faces flush beside it.
    pub(crate) fn mark_last_quad(&mut self, open: u8, blends: u8, turns: bool, neighbors: [f32; 4]) {
        let start = self.colors.len() - 4;
        for color in &mut self.colors[start..] {
            color[0] = blends;
            color[1] = if turns { 255 } else { 0 };
            color[3] = open;
        }
        self.neighbors[start..].fill(neighbors);
    }
}

fn unit(axis: usize) -> [f32; 3] {
    let mut vector = [0.0; 3];
    vector[axis] = 1.0;
    vector
}
