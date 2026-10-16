//! A tile's column tops: what its children morph from, and how far its parent's
//! coarser columns miss it.

use super::source::{CELLS, GRID, Sample};

pub const SIDE: usize = CELLS as usize + 1;

pub struct Surface {
    pub heights: Vec<f32>,
    pub error: f32,
    pub shore: bool,
}

/// Where cell `(x, z)` sits in a tile's samples, which carry a one-cell border ring.
pub(super) fn index(x: i32, z: i32) -> usize {
    ((z + 1) * GRID + x + 1) as usize
}

pub(super) fn at(samples: &[Sample], x: i32, z: i32) -> Sample {
    samples[index(x, z)]
}

/// The sample index of the parent column standing over cell `index`. A tile's parity
/// says which half of its parent it covers, so which of its samples the parent shares.
pub(super) fn parent_index(index: i32, parity: i32) -> i32 {
    (index + parity).div_euclid(2) * 2 - parity
}

impl Surface {
    pub fn new(samples: &[Sample], parity: [i32; 2]) -> Self {
        let heights = (0..SIDE * SIDE).map(|i| at(samples, (i % SIDE) as i32, (i / SIDE) as i32).ground.top).collect();
        let wet = samples.iter().filter(|sample| sample.water.is_some()).count();
        Self { heights, error: coarsening_error(samples, parity), shore: wet > 0 && wet < samples.len() }
    }
}

/// How far any column top sits from the parent column that would stand in for it.
fn coarsening_error(samples: &[Sample], parity: [i32; 2]) -> f32 {
    let mut error = 0.0_f32;
    for z in 0..CELLS {
        for x in 0..CELLS {
            let coarse = at(samples, parent_index(x, parity[0]), parent_index(z, parity[1])).ground.top;
            error = error.max((at(samples, x, z).ground.top - coarse).abs());
        }
    }
    error
}
