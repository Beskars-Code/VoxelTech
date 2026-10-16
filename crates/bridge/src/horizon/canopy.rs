//! Closed far-forest crown layers, independent of the ground and its morph.

use mesher::MeshData;

use super::mesh::{Tile, quad, top, wall};
use super::source::{CELLS, Layer, Sample};

pub(super) fn row(mesh: &mut MeshData, tile: &Tile, z: i32, inside: &dyn Fn(i32, i32) -> bool) {
    let mut x = 0;
    while x < CELLS {
        let Some(layer) = tile.at(x, z).canopy.filter(|_| inside(x, z)) else { x += 1; continue };
        let end = tile.run_end(x, z, &|next| inside(next, z), same_canopy);
        let size = [(end - x) as f32 * tile.stride, tile.stride];
        top(mesh, tile.corner(x, z), size, layer, 0.0);
        bottom(mesh, tile.corner(x, z), size, layer);
        for cell in x..end { sides(mesh, tile, cell, z, layer, inside); }
        x = end;
    }
}

fn same_canopy(a: Sample, b: Sample) -> bool {
    a.canopy == b.canopy
}

fn bottom(mesh: &mut MeshData, [x, z]: [f32; 2], [width, depth]: [f32; 2], layer: Layer) {
    let y = layer.bottom;
    quad(mesh, [[x, y, z + depth], [x, y, z], [x + width, y, z], [x + width, y, z + depth]], [0.0, -1.0, 0.0], layer.color, [0.0; 4]);
}

fn sides(mesh: &mut MeshData, tile: &Tile, x: i32, z: i32, layer: Layer, inside: &dyn Fn(i32, i32) -> bool) {
    for direction in [(-1, 0), (1, 0), (0, -1), (0, 1)] {
        let neighbor = neighbor(tile, x + direction.0, z + direction.1, inside);
        let lower_top = neighbor.map_or(layer.top, |other| layer.top.min(other.bottom));
        let upper_bottom = neighbor.map_or(layer.top, |other| layer.bottom.max(other.top));
        side(mesh, tile, [x, z], direction, layer, [layer.bottom, lower_top]);
        side(mesh, tile, [x, z], direction, layer, [upper_bottom, layer.top]);
    }
}

fn neighbor(tile: &Tile, x: i32, z: i32, inside: &dyn Fn(i32, i32) -> bool) -> Option<Layer> {
    if !(0..CELLS).contains(&x) { return None; }
    if !(0..CELLS).contains(&z) { return None; }
    if !inside(x, z) { return None; }
    tile.at(x, z).canopy
}

fn side(mesh: &mut MeshData, tile: &Tile, [x, z]: [i32; 2], direction: (i32, i32), layer: Layer, [bottom, top]: [f32; 2]) {
    if bottom >= top { return; }
    wall(mesh, tile.corner(x, z), tile.stride, direction, Layer { bottom, top, ..layer }, bottom, [0.0; 2]);
}
