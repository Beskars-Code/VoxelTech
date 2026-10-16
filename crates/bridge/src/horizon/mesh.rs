//! Block columns at every level: a flat top per cell, walls where a neighbor sits
//! lower, flat colors. Equal neighbors along a row share one top.

use mesher::MeshData;

use super::source::{CELLS, Horizon, Layer, Overrides, Sample, Strip};
use super::surface::{self, SIDE, Surface};

pub(super) struct Tile<'a> {
    samples: &'a [Sample],
    lifts: &'a [f32],
    pub(super) stride: f32,
    /// How far a wall on the tile's edge reaches below its column, to stay under a coarser
    /// neighbor's columns: two strides, or more where this tile's own relief exceeds that.
    edge_depth: f32,
}

impl Horizon {
    /// Meshes one tile. `parent` holds the parent tile's column tops when this tile
    /// morphs from it: every vertex then carries, in u, how far it starts above its place.
    pub fn mesh(&self, tile_x: i32, tile_z: i32, level: u8, strips: &[Strip], parent: Option<&[f32]>) -> (MeshData, MeshData, Surface) {
        let stride = 1_i64 << level;
        let span = i64::from(CELLS) * stride;
        let (x0, z0) = (i64::from(tile_x) * span, i64::from(tile_z) * span);
        let overrides = Overrides::new(strips);
        let samples = self.samples(x0, z0, stride, &overrides);
        let parity = [tile_x.rem_euclid(2), tile_z.rem_euclid(2)];
        let surface = Surface::new(&samples, parity);
        let lifts = parent.map_or_else(|| vec![0.0; samples.len()], |parent| lifts(&samples, parent, parity));
        let edge_depth = (2.0 * stride as f32).max(surface.error + stride as f32);
        let tile = Tile { samples: &samples, lifts: &lifts, stride: stride as f32, edge_depth };
        let mut solid = super::features::mesh(self, x0, z0, stride, &overrides);
        let mut liquid = MeshData::default();
        let inside = |x: i32, z: i32| self.intersects(x0 + i64::from(x) * stride, z0 + i64::from(z) * stride, stride);
        for z in 0..CELLS {
            let in_row = |x| inside(x, z);
            ground_row(&mut solid, &tile, z, &in_row);
            water_row(&mut liquid, &tile, z, &in_row);
            super::canopy::row(&mut solid, &tile, z, &inside);
        }
        self.clip(&mut solid, x0, z0);
        self.clip(&mut liquid, x0, z0);
        (solid, liquid, surface)
    }

    fn intersects(&self, x: i64, z: i64, stride: i64) -> bool {
        let border = i64::from(self.half_size);
        x < border && x + stride > -border && z < border && z + stride > -border
    }

    fn clip(&self, mesh: &mut MeshData, x0: i64, z0: i64) {
        let border = i64::from(self.half_size);
        for position in &mut mesh.positions {
            position[0] = position[0].clamp((-border - x0) as f32, (border - x0) as f32);
            position[2] = position[2].clamp((-border - z0) as f32, (border - z0) as f32);
        }
    }
}

impl Tile<'_> {
    pub(super) fn at(&self, x: i32, z: i32) -> Sample {
        surface::at(self.samples, x, z)
    }

    fn lift(&self, x: i32, z: i32) -> f32 {
        self.lifts[surface::index(x, z)]
    }

    pub(super) fn corner(&self, x: i32, z: i32) -> [f32; 2] {
        [x as f32 * self.stride, z as f32 * self.stride]
    }

    /// The cell past the last one from `x` that `same` as cell `x` and lies in the world.
    pub(super) fn run_end(&self, x: i32, z: i32, inside: &dyn Fn(i32) -> bool, same: impl Fn(Sample, Sample) -> bool) -> i32 {
        let first = self.at(x, z);
        let mut end = x + 1;
        while end < CELLS && inside(end) && same(first, self.at(end, z)) { end += 1; }
        end
    }
}

/// How far each column must start above its place to meet the parent column over it.
fn lifts(samples: &[Sample], parent: &[f32], parity: [i32; 2]) -> Vec<f32> {
    let mut lifts = Vec::with_capacity(samples.len());
    for z in -1..=CELLS {
        for x in -1..=CELLS {
            // The clamp only touches the west and north border ring, whose lifts no wall reads.
            let px = (x + parity[0] * CELLS).div_euclid(2).clamp(0, SIDE as i32 - 1) as usize;
            let pz = (z + parity[1] * CELLS).div_euclid(2).clamp(0, SIDE as i32 - 1) as usize;
            lifts.push(parent[pz * SIDE + px] - surface::at(samples, x, z).ground.top);
        }
    }
    lifts
}

fn ground_row(mesh: &mut MeshData, tile: &Tile, z: i32, inside: &dyn Fn(i32) -> bool) {
    let mut x = 0;
    while x < CELLS {
        if !inside(x) { x += 1; continue; }
        let layer = tile.at(x, z).ground;
        let lift = tile.lift(x, z);
        let end = tile.run_end(x, z, inside, same_ground)
            .min((x + 1..CELLS).find(|&next| tile.lift(next, z) != lift).unwrap_or(CELLS));
        if layer.top > 0.0 {
            top(mesh, tile.corner(x, z), [(end - x) as f32 * tile.stride, tile.stride], layer, lift);
            for cell in x..end { walls(mesh, tile, cell, z); }
        }
        x = end;
    }
}

fn water_row(mesh: &mut MeshData, tile: &Tile, z: i32, inside: &dyn Fn(i32) -> bool) {
    let mut x = 0;
    while x < CELLS {
        let Some(water) = tile.at(x, z).water.filter(|_| inside(x)) else { x += 1; continue };
        let end = tile.run_end(x, z, inside, same_water);
        top(mesh, tile.corner(x, z), [(end - x) as f32 * tile.stride, tile.stride], water, 0.0);
        x = end;
    }
}

fn same_ground(a: Sample, b: Sample) -> bool {
    a.ground.top == b.ground.top && a.ground.color == b.ground.color
}

fn same_water(a: Sample, b: Sample) -> bool {
    match (a.water, b.water) {
        (Some(a), Some(b)) => a.top == b.top && a.color == b.color,
        _ => false,
    }
}

fn walls(mesh: &mut MeshData, tile: &Tile, x: i32, z: i32) {
    let layer = tile.at(x, z).ground;
    let lift = tile.lift(x, z);
    for (dx, dz) in [(-1, 0), (1, 0), (0, -1), (0, 1)] {
        let edge = !(0..CELLS).contains(&(x + dx)) || !(0..CELLS).contains(&(z + dz));
        let neighbor = tile.at(x + dx, z + dz).ground.top.max(layer.bottom);
        let bottom = if edge { neighbor.min(layer.top - tile.edge_depth) } else { neighbor };
        if bottom >= layer.top { continue; }
        let floor_lift = if edge { lift } else { tile.lift(x + dx, z + dz) };
        wall(mesh, tile.corner(x, z), tile.stride, (dx, dz), layer, bottom, [floor_lift, lift]);
    }
}

pub(super) fn top(mesh: &mut MeshData, [x, z]: [f32; 2], [width, depth]: [f32; 2], layer: Layer, lift: f32) {
    let y = layer.top;
    quad(mesh, [[x, y, z], [x, y, z + depth], [x + width, y, z + depth], [x + width, y, z]], [0.0, 1.0, 0.0], layer.color, [lift; 4]);
}

pub(super) fn wall(mesh: &mut MeshData, [x, z]: [f32; 2], size: f32, (dx, dz): (i32, i32), layer: Layer, bottom: f32, [floor_lift, lift]: [f32; 2]) {
    let (a, b) = match (dx, dz) {
        (-1, 0) => ([x, z + size], [x, z]),
        (1, 0) => ([x + size, z], [x + size, z + size]),
        (0, -1) => ([x, z], [x + size, z]),
        _ => ([x + size, z + size], [x, z + size]),
    };
    let corners = [[b[0], bottom, b[1]], [a[0], bottom, a[1]], [a[0], layer.top, a[1]], [b[0], layer.top, b[1]]];
    quad(mesh, corners, [dx as f32, 0.0, dz as f32], layer.side, [floor_lift, floor_lift, lift, lift]);
}

pub(super) fn quad(mesh: &mut MeshData, positions: [[f32; 3]; 4], normal: [f32; 3], color: [u8; 3], lifts: [f32; 4]) {
    let base = mesh.positions.len() as u32;
    let tangent = tangent(normal);
    let bitangent = [normal[1] * tangent[2] - normal[2] * tangent[1], normal[2] * tangent[0] - normal[0] * tangent[2], normal[0] * tangent[1] - normal[1] * tangent[0]];
    for (position, lift) in positions.into_iter().zip(lifts) {
        mesh.positions.push(position);
        mesh.normals.push(normal);
        mesh.tangents.push(tangent);
        mesh.bitangents.push(bitangent);
        mesh.uvs.push([lift, 0.0]);
        mesh.tiles.push(0);
        mesh.colors.push([color[0], color[1], color[2], 255]);
    }
    mesh.indices.extend([base, base + 1, base + 2, base, base + 2, base + 3]);
}

fn tangent(normal: [f32; 3]) -> [f32; 3] {
    let length = (normal[0] * normal[0] + normal[1] * normal[1]).sqrt();
    if length < 0.001 { return [1.0, 0.0, 0.0]; }
    [normal[1] / length, -normal[0] / length, 0.0]
}
