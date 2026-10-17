//! An orthographic view of voxels: where each pixel's ray starts, and the
//! first voxel it meets, walked voxel by voxel (Amanatides and Woo).

use content::Rgb;

use crate::Voxels;

pub(crate) type Vec3 = [f32; 3];

/// How far behind the view's center the rays start.
const RAY_START: f32 = 100.0;

/// The first voxel a ray meets: its color, the face it entered by, as an
/// axis (0 x, 1 y, 2 z) and the sign of that face's outward normal, and how far along the ray it is.
#[derive(Clone, Copy)]
pub(crate) struct Hit {
    pub color: Rgb,
    pub axis: usize,
    pub sign: i32,
    pub distance: f32,
}

/// A square view looking along `forward` at `center`, covering `half_extent` voxels each way.
pub(crate) struct View {
    pub forward: Vec3,
    pub right: Vec3,
    pub up: Vec3,
    pub center: Vec3,
    pub half_extent: f32,
}

impl View {
    /// Looking along `direction` (`x` east, `y` up, `z` south), with up as close to `y` as it gets.
    pub fn new(direction: Vec3, center: Vec3, half_extent: f32) -> Self {
        let forward = normalize(direction);
        let right = normalize(cross(forward, [0.0, 1.0, 0.0]));
        Self { forward, right, up: cross(right, forward), center, half_extent }
    }

    /// The first voxel under each pixel of a `pixels`-wide square, rows top to bottom.
    pub fn trace_all(&self, voxels: &impl Voxels, pixels: usize) -> Vec<Option<Hit>> {
        if voxels.size().contains(&0) {
            return vec![None; pixels * pixels];
        }
        let size = voxels.size().map(|side| side as f32);
        (0..pixels * pixels).map(|at| trace(voxels, size, self.ray_start(at, pixels), self.forward)).collect()
    }

    /// Where pixel `at` of a `pixels`-wide square starts its ray, which runs along `forward`.
    pub fn ray_start(&self, at: usize, pixels: usize) -> Vec3 {
        let across = |index: usize| ((index as f32 + 0.5) / pixels as f32 * 2.0 - 1.0) * self.half_extent;
        let (u, v) = (across(at % pixels), -across(at / pixels));
        add(add(self.center, scale(self.right, u)), add(scale(self.up, v), scale(self.forward, -RAY_START)))
    }
}

/// Walks the ray voxel by voxel and returns the first solid one.
pub(crate) fn trace(voxels: &impl Voxels, size: Vec3, origin: Vec3, direction: Vec3) -> Option<Hit> {
    let (entry, mut axis) = enter_box(size, origin, direction)?;
    let start = add(origin, scale(direction, entry + 1e-4));
    let mut voxel = [0, 1, 2].map(|a| (start[a].floor() as i32).clamp(0, size[a] as i32 - 1));
    let step = direction.map(|d| if d > 0.0 { 1 } else if d < 0.0 { -1 } else { 0 });
    let delta = direction.map(|d| if d == 0.0 { f32::INFINITY } else { 1.0 / d.abs() });
    let mut next = [0, 1, 2].map(|a| boundary_distance(start[a], voxel[a], step[a], delta[a]));
    let mut distance = entry;
    loop {
        if let Some(color) = voxels.color_at(voxel[0] as usize, voxel[1] as usize, voxel[2] as usize) {
            return Some(Hit { color, axis, sign: -step[axis], distance });
        }
        axis = (0..3).min_by(|&a, &b| next[a].total_cmp(&next[b])).expect("three axes");
        distance = entry + next[axis];
        voxel[axis] += step[axis];
        if !(0..size[axis] as i32).contains(&voxel[axis]) {
            return None;
        }
        next[axis] += delta[axis];
    }
}

/// Distance along the ray from `position` to the next voxel boundary on one axis.
fn boundary_distance(position: f32, voxel: i32, step: i32, delta: f32) -> f32 {
    match step {
        1 => (voxel as f32 + 1.0 - position) * delta,
        -1 => (position - voxel as f32) * delta,
        _ => f32::INFINITY,
    }
}

/// Where the ray enters the box from the origin to `size`, and the axis of the face it crosses.
fn enter_box(size: Vec3, origin: Vec3, direction: Vec3) -> Option<(f32, usize)> {
    let (mut near, mut far, mut axis) = (f32::NEG_INFINITY, f32::INFINITY, 0);
    for a in 0..3 {
        let (t0, t1) = ((0.0 - origin[a]) / direction[a], (size[a] - origin[a]) / direction[a]);
        let (low, high) = (t0.min(t1), t0.max(t1));
        if low > near {
            (near, axis) = (low, a);
        }
        far = far.min(high);
    }
    (near <= far && far > 0.0).then_some((near, axis))
}

pub(crate) fn dot(a: Vec3, b: Vec3) -> f32 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}

pub(crate) fn sub(a: Vec3, b: Vec3) -> Vec3 {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}

pub(crate) fn add(a: Vec3, b: Vec3) -> Vec3 {
    [a[0] + b[0], a[1] + b[1], a[2] + b[2]]
}

pub(crate) fn scale(a: Vec3, factor: f32) -> Vec3 {
    a.map(|value| value * factor)
}

fn cross(a: Vec3, b: Vec3) -> Vec3 {
    [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
}

fn normalize(a: Vec3) -> Vec3 {
    scale(a, 1.0 / dot(a, a).sqrt())
}
