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
    /// Position across the face, 0 to 1 on each axis (a details skirt stands
    /// on its face's edge, at 0 or 1 across it).
    pub uvs: Vec<[f32; 2]>,
    /// The face's tile in the tile atlas.
    pub tiles: Vec<u32>,
    /// Red, green, blue, alpha. Cutout faces use green for relief depth and blue for contacts
    /// (+x, -x, +y, -y, +z, -z bits); alpha remains opaque-neighbor openness.
    /// Details volumes keep in blue how deep in the volume a vertex lies (`set_last_quad_depth`).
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
    /// Gives a cutout quad its relief edge band and touching same-family block directions.
    pub(crate) fn set_last_quad_connections(&mut self, depth: u8, connections: u8) {
        let start = self.colors.len() - 4;
        for color in &mut self.colors[start..] {
            color[1] = depth;
            color[2] = connections;
        }
    }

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

    /// Puts `depth` in the color's blue of the quad just added: how deep in its details volume it lies (0 on the shell).
    pub(crate) fn set_last_quad_depth(&mut self, depth: u8) {
        let start = self.colors.len() - 4;
        for color in &mut self.colors[start..] {
            color[2] = depth;
        }
    }

    /// Closes the details volume of the shell quad whose corners start at vertex `shell` along its edge facing `edge`:
    /// a skirt from the shell down to the face, `drop` blocks away along `axis` (the face's), facing out past that edge.
    /// It shares the shell's two corners on that edge and adds two on the face, copies of them (normal, texture axes and
    /// coordinates, tile, neighbors, colors) but for their place and their color's blue: 255, as deep in the volume as
    /// it goes (the shell's corners keep 0). So the skirt shades as part of the face, whatever side it faces itself.
    pub(crate) fn add_skirt(&mut self, shell: usize, axis: usize, edge: Direction, drop: f32) {
        let side = |index: usize| self.positions[index][edge.axis];
        let outer = (shell..shell + 4).map(side).fold(if edge.positive { f32::MIN } else { f32::MAX }, |best, value| {
            if edge.positive { best.max(value) } else { best.min(value) }
        });
        let mut on_edge = (shell..shell + 4).filter(|&index| side(index) == outer);
        let (Some(mut a), Some(mut b)) = (on_edge.next(), on_edge.next()) else { return };
        let below = |mut position: [f32; 3]| {
            position[axis] += drop;
            position
        };
        // Counter-clockwise seen from past the edge, like every other quad.
        let (pa, pb) = (self.positions[a], self.positions[b]);
        let pc = below(pb);
        let (ab, ac) = ([0, 1, 2].map(|i| pb[i] - pa[i]), [0, 1, 2].map(|i| pc[i] - pa[i]));
        let facing = ab[(edge.axis + 1) % 3] * ac[(edge.axis + 2) % 3] - ab[(edge.axis + 2) % 3] * ac[(edge.axis + 1) % 3];
        if (facing > 0.0) != edge.positive {
            std::mem::swap(&mut a, &mut b);
        }
        let first = self.positions.len();
        for corner in [b, a] {
            let position = below(self.positions[corner]);
            self.positions.push(position);
            self.normals.push(self.normals[corner]);
            self.tangents.push(self.tangents[corner]);
            self.bitangents.push(self.bitangents[corner]);
            self.uvs.push(self.uvs[corner]);
            self.tiles.push(self.tiles[corner]);
            let mut color = self.colors[corner];
            color[2] = 255;
            self.colors.push(color);
            self.neighbors.push(self.neighbors[corner]);
        }
        let [a, b, below_b, below_a] = [a, b, first, first + 1].map(|index| index as u32);
        self.indices.extend([a, b, below_b, a, below_b, below_a]);
    }
}

fn unit(axis: usize) -> [f32; 3] {
    let mut vector = [0.0; 3];
    vector[axis] = 1.0;
    vector
}
