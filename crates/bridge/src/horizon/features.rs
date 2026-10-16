use std::collections::BTreeMap;

use mesher::{MeshData, merge_faces};

use worldgen::generate::Part;

use super::mesh::quad;
use super::source::{BOXED_FEATURES, CELLS, Horizon, Overrides};

type Cell = ([i64; 3], u16);
type Bins = BTreeMap<Cell, Bounds>;
type Faces = BTreeMap<Face, Vec<Bounds>>;

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
struct Face {
    orientation: usize,
    plane: i64,
    number: u16,
    color: [u8; 3],
}

#[derive(Clone, Copy)]
struct Bounds {
    min: [i64; 3],
    max: [i64; 3],
}

pub(super) fn mesh(horizon: &Horizon, x0: i64, z0: i64, stride: i64, overrides: &Overrides) -> MeshData {
    let mut mesh = MeshData::default();
    if stride > BOXED_FEATURES { return mesh; }
    let span = i64::from(CELLS) * stride;
    let border = i64::from(horizon.half_size);
    let clip = Bounds {
        min: [x0.max(-border), 0, z0.max(-border)],
        max: [(x0 + span).min(border), i64::from(horizon.height), (z0 + span).min(border)],
    };
    let steps = [stride.clamp(1, 8), stride.clamp(1, 4), stride.clamp(1, 8)];
    let mut bins = Bins::new();
    for feature in horizon.plan.features_near(x0, z0, span) {
        feature.blocks(|x, y, z, number, part| {
            // Carved blocks (a pool's water, rim and cleared air) are left out of the far terrain.
            if part == Part::Carve { return; }
            collect(&mut bins, [x, i64::from(y), z], number, steps, clip, |x, z| {
                authoritative(horizon, overrides, (x0, z0, stride), x, z)
            });
        });
    }
    draw(&mut mesh, horizon, &bins, [x0, z0]);
    mesh
}

fn authoritative(horizon: &Horizon, overrides: &Overrides, (x0, z0, stride): (i64, i64, i64), x: i64, z: i64) -> bool {
    let sample_x = horizon.clamp(x0 + (x - x0).div_euclid(stride) * stride);
    let sample_z = horizon.clamp(z0 + (z - z0).div_euclid(stride) * stride);
    overrides.contains(sample_x, sample_z)
}

fn collect(bins: &mut Bins, position: [i64; 3], number: u16, steps: [i64; 3], clip: Bounds, authoritative: impl Fn(i64, i64) -> bool) {
    if !clip.contains(position) { return; }
    if authoritative(position[0], position[2]) { return; }
    let key = std::array::from_fn(|axis| position[axis].div_euclid(steps[axis]));
    let block = Bounds { min: position, max: position.map(|value| value + 1) };
    bins.entry((key, number)).and_modify(|bounds| bounds.include(block)).or_insert(block);
}

fn draw(mesh: &mut MeshData, horizon: &Horizon, bins: &Bins, origin: [i64; 2]) {
    let mut faces = Faces::new();
    for (&cell, &bounds) in bins {
        for axis in 0..3 {
            let color = if axis == 1 { horizon.color(cell.1) } else { horizon.side_color(cell.1) };
            collect_faces(&mut faces, bins, cell, bounds, axis, color);
        }
    }
    for (face, rectangles) in faces {
        draw_faces(mesh, face, &rectangles, origin);
    }
}

fn collect_faces(faces: &mut Faces, bins: &Bins, cell: Cell, bounds: Bounds, axis: usize, color: [u8; 3]) {
    for direction in [-1, 1] {
        if hidden(bins, cell.0, bounds, axis, direction) { continue; }
        let face = Face {
            orientation: axis * 2 + usize::from(direction > 0),
            plane: if direction > 0 { bounds.max[axis] } else { bounds.min[axis] },
            number: cell.1,
            color,
        };
        faces.entry(face).or_default().push(bounds);
    }
}

fn draw_faces(mesh: &mut MeshData, face: Face, rectangles: &[Bounds], origin: [i64; 2]) {
    let axis = face.orientation / 2;
    let mut normal = [0.0; 3];
    normal[axis] = if face.orientation.is_multiple_of(2) { -1.0 } else { 1.0 };
    let merged = merge_rectangles(face, rectangles);
    let rectangles = merged.as_deref().unwrap_or(rectangles);
    for &bounds in rectangles { quad(mesh, bounds.face(face.orientation, origin), normal, face.color, [0.0; 4]); }
}

fn merge_rectangles(face: Face, rectangles: &[Bounds]) -> Option<Vec<Bounds>> {
    if rectangles.len() == 1 { return None; }
    let axis = face.orientation / 2;
    let (u_axis, v_axis) = ((axis + 1) % 3, (axis + 2) % 3);
    let mut extent = rectangles[0];
    for &bounds in &rectangles[1..] { extent.include(bounds); }
    let width = (extent.max[u_axis] - extent.min[u_axis]) as usize;
    let height = (extent.max[v_axis] - extent.min[v_axis]) as usize;
    let mut mask = vec![0; width.checked_mul(height).expect("horizon feature face mask dimensions")];
    for &bounds in rectangles { fill_face(&mut mask, width, bounds, extent, [u_axis, v_axis]); }
    let mut merged = Vec::new();
    merge_faces(&mut mask, width, height, |u, v, run, rows, _| {
        if merged.len() >= rectangles.len() { return; }
        let mut bounds = extent;
        bounds.min[axis] = face.plane;
        bounds.max[axis] = face.plane;
        bounds.min[u_axis] = extent.min[u_axis] + u as i64;
        bounds.max[u_axis] = bounds.min[u_axis] + run as i64;
        bounds.min[v_axis] = extent.min[v_axis] + v as i64;
        bounds.max[v_axis] = bounds.min[v_axis] + rows as i64;
        merged.push(bounds);
    });
    if merged.len() >= rectangles.len() { return None; }
    Some(merged)
}

fn fill_face(mask: &mut [u32], width: usize, bounds: Bounds, extent: Bounds, [u_axis, v_axis]: [usize; 2]) {
    let start = (bounds.min[u_axis] - extent.min[u_axis]) as usize;
    let end = (bounds.max[u_axis] - extent.min[u_axis]) as usize;
    let first_row = (bounds.min[v_axis] - extent.min[v_axis]) as usize;
    let last_row = (bounds.max[v_axis] - extent.min[v_axis]) as usize;
    for row in first_row..last_row { mask[row * width + start..row * width + end].fill(1); }
}

fn hidden(bins: &Bins, cell: [i64; 3], bounds: Bounds, axis: usize, direction: i64) -> bool {
    let mut neighbor = cell;
    neighbor[axis] += direction;
    let here = bins.range((cell, 0)..=(cell, u16::MAX));
    let adjacent = bins.range((neighbor, 0)..=(neighbor, u16::MAX));
    here.chain(adjacent).any(|(_, other)| other.covers(bounds, axis, direction))
}

impl Bounds {
    fn contains(self, point: [i64; 3]) -> bool {
        (0..3).all(|axis| self.min[axis] <= point[axis] && point[axis] < self.max[axis])
    }

    fn include(&mut self, other: Self) {
        for axis in 0..3 {
            self.min[axis] = self.min[axis].min(other.min[axis]);
            self.max[axis] = self.max[axis].max(other.max[axis]);
        }
    }

    fn covers(self, face: Self, axis: usize, direction: i64) -> bool {
        let touches = if direction > 0 { self.min[axis] == face.max[axis] } else { self.max[axis] == face.min[axis] };
        touches && (0..3).filter(|&other| other != axis).all(|other| self.min[other] <= face.min[other] && self.max[other] >= face.max[other])
    }

    fn face(self, face: usize, [x0, z0]: [i64; 2]) -> [[f32; 3]; 4] {
        const CORNERS: [[[usize; 3]; 4]; 6] = [
            [[0, 0, 0], [0, 0, 1], [0, 1, 1], [0, 1, 0]],
            [[1, 0, 1], [1, 0, 0], [1, 1, 0], [1, 1, 1]],
            [[0, 0, 1], [0, 0, 0], [1, 0, 0], [1, 0, 1]],
            [[0, 1, 0], [0, 1, 1], [1, 1, 1], [1, 1, 0]],
            [[1, 0, 0], [0, 0, 0], [0, 1, 0], [1, 1, 0]],
            [[0, 0, 1], [1, 0, 1], [1, 1, 1], [0, 1, 1]],
        ];
        let edges = [self.min, self.max];
        CORNERS[face].map(|corner| [
            (edges[corner[0]][0] - x0) as f32,
            edges[corner[1]][1] as f32,
            (edges[corner[2]][2] - z0) as f32,
        ])
    }
}
