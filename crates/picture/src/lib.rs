//! Draws voxels into pixels with an orthographic view, tracing each voxel
//! exactly: blocktool's previews and the game's item icons. A creature is
//! drawn as a `Figure`, its parts placed in one box.

mod figure;

use content::{Rgb, VoxelModel};

pub use figure::Figure;

type Vec3 = [f32; 3];

const LIGHT: Vec3 = [0.36, 0.8, 0.48];

/// Something made of voxels: a block model or a posed creature.
pub trait Voxels {
    fn size(&self) -> [usize; 3];
    fn color_at(&self, x: usize, y: usize, z: usize) -> Option<Rgb>;
}

impl Voxels for VoxelModel {
    fn size(&self) -> [usize; 3] {
        VoxelModel::size(self)
    }

    fn color_at(&self, x: usize, y: usize, z: usize) -> Option<Rgb> {
        VoxelModel::color_at(self, x, y, z)
    }
}

/// A square view looking along `direction` (`x` east, `y` up, `z` south),
/// `pixels` wide, covering `half_extent` voxels each way from the center.
/// Rows run top to bottom; `None` where nothing was hit.
pub fn render(voxels: &impl Voxels, direction: Vec3, half_extent: f32, pixels: usize) -> Vec<Option<Rgb>> {
    if voxels.size().contains(&0) {
        return vec![None; pixels * pixels];
    }
    let size = voxels.size().map(|side| side as f32);
    let forward = normalize(direction);
    let right = normalize(cross(forward, [0.0, 1.0, 0.0]));
    let up = cross(right, forward);
    let center = size.map(|side| side / 2.0);
    let mut image = vec![None; pixels * pixels];
    for row in 0..pixels {
        for col in 0..pixels {
            let u = ((col as f32 + 0.5) / pixels as f32 * 2.0 - 1.0) * half_extent;
            let v = (1.0 - (row as f32 + 0.5) / pixels as f32 * 2.0) * half_extent;
            let origin = add(add(center, scale(right, u)), add(scale(up, v), scale(forward, -100.0)));
            image[row * pixels + col] = trace(voxels, size, origin, forward);
        }
    }
    image
}

/// Walks the ray voxel by voxel (Amanatides and Woo) and shades the first solid one.
fn trace(voxels: &impl Voxels, size: Vec3, origin: Vec3, direction: Vec3) -> Option<Rgb> {
    let (entry, mut axis) = enter_box(size, origin, direction)?;
    let start = add(origin, scale(direction, entry + 1e-4));
    let mut voxel = [0, 1, 2].map(|a| (start[a].floor() as i32).clamp(0, size[a] as i32 - 1));
    let step = direction.map(|d| if d > 0.0 { 1 } else if d < 0.0 { -1 } else { 0 });
    let delta = direction.map(|d| if d == 0.0 { f32::INFINITY } else { 1.0 / d.abs() });
    let mut next = [0, 1, 2].map(|a| boundary_distance(start[a], voxel[a], step[a], delta[a]));
    loop {
        if let Some(color) = voxels.color_at(voxel[0] as usize, voxel[1] as usize, voxel[2] as usize) {
            return Some(shade(color, axis, -step[axis]));
        }
        axis = (0..3).min_by(|&a, &b| next[a].total_cmp(&next[b])).expect("three axes");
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

/// Simple light from above, so each face reads at a different brightness.
fn shade(color: Rgb, axis: usize, normal_sign: i32) -> Rgb {
    let facing = LIGHT[axis] * normal_sign as f32;
    let brightness = 0.7 + 0.3 * facing.max(-0.5);
    color.map(|channel| (channel as f32 * brightness).clamp(0.0, 255.0) as u8)
}

fn add(a: Vec3, b: Vec3) -> Vec3 {
    [a[0] + b[0], a[1] + b[1], a[2] + b[2]]
}

fn scale(a: Vec3, factor: f32) -> Vec3 {
    a.map(|value| value * factor)
}

fn cross(a: Vec3, b: Vec3) -> Vec3 {
    [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
}

fn normalize(a: Vec3) -> Vec3 {
    let length = (a[0] * a[0] + a[1] * a[1] + a[2] * a[2]).sqrt();
    scale(a, 1.0 / length)
}
