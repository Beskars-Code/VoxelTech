//! Rays through a voxel model: a player aiming at a plant hits its stick or its
//! blades, not the air around them, and the box its voxels fill outlines it.

use super::voxel_model::VoxelModel;

impl VoxelModel {
    /// Whether a ray from `origin` along `direction`, in the model's own voxels (x east, y up, z south, its lowest
    /// corner at 0), meets one of its voxels.
    pub fn hit_by(&self, origin: [f32; 3], direction: [f32; 3]) -> bool {
        // A ray that goes nowhere hits nothing (and would never leave its first voxel).
        if direction.iter().any(|along| !along.is_finite()) || direction == [0.0; 3] {
            return false;
        }
        let Some(entry) = self.entry(origin, direction) else { return false };
        let start = std::array::from_fn(|axis| origin[axis] + direction[axis] * entry);
        self.walk(start, direction)
    }

    /// The smallest box holding all its voxels, as its lowest and highest corners in voxels; `None` when it is empty.
    pub fn bounds(&self) -> Option<([usize; 3], [usize; 3])> {
        let [width, height, depth] = self.size();
        let mut bounds: Option<([usize; 3], [usize; 3])> = None;
        for z in 0..depth {
            for y in 0..height {
                for x in (0..width).filter(|&x| self.color_at(x, y, z).is_some()) {
                    let (low, high) = bounds.get_or_insert(([x, y, z], [x, y, z]));
                    *low = [low[0].min(x), low[1].min(y), low[2].min(z)];
                    *high = [high[0].max(x), high[1].max(y), high[2].max(z)];
                }
            }
        }
        bounds
    }

    /// How far along the ray it enters the model's box (0 when it starts inside), or `None` when it misses the box.
    fn entry(&self, origin: [f32; 3], direction: [f32; 3]) -> Option<f32> {
        let (mut enter, mut leave) = (0.0_f32, f32::INFINITY);
        for axis in 0..3 {
            let side = self.size()[axis] as f32;
            if direction[axis] == 0.0 {
                if !(0.0..=side).contains(&origin[axis]) { return None; }
                continue;
            }
            let [near, far] = [0.0, side].map(|plane| (plane - origin[axis]) / direction[axis]);
            enter = enter.max(near.min(far));
            leave = leave.min(near.max(far));
        }
        (enter <= leave).then_some(enter)
    }

    /// Steps voxel by voxel from `start`, on or inside the model's box, until a voxel or the box's far side
    /// (Amanatides and Woo).
    fn walk(&self, start: [f32; 3], direction: [f32; 3]) -> bool {
        let size = self.size();
        let mut voxel: [isize; 3] = std::array::from_fn(|axis| (start[axis].floor() as isize).clamp(0, size[axis] as isize - 1));
        let step = direction.map(sign);
        // Voxels of ray per voxel crossed along each axis; infinite along an axis it does not move on.
        let delta = direction.map(|along| 1.0 / along.abs());
        let mut next: [f32; 3] = std::array::from_fn(|axis| next_boundary(start[axis], voxel[axis], step[axis]) * delta[axis]);
        while (0..3).all(|axis| (0..size[axis] as isize).contains(&voxel[axis])) {
            if self.color_at(voxel[0] as usize, voxel[1] as usize, voxel[2] as usize).is_some() {
                return true;
            }
            let axis = (0..3).min_by(|&a, &b| next[a].total_cmp(&next[b])).expect("three axes");
            voxel[axis] += step[axis];
            next[axis] += delta[axis];
        }
        false
    }
}

/// -1, 0 or 1 by which way a ray moves along one axis.
fn sign(along: f32) -> isize {
    if along > 0.0 { 1 } else if along < 0.0 { -1 } else { 0 }
}

/// How far, in voxels along one axis, `at` is from the next voxel side the ray crosses going `step` (infinite
/// when it does not move along that axis).
fn next_boundary(at: f32, voxel: isize, step: isize) -> f32 {
    match step {
        1 => (voxel + 1) as f32 - at,
        -1 => at - voxel as f32,
        _ => f32::INFINITY,
    }
}
