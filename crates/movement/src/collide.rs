//! Moving a box through the block grid without entering a solid block. The
//! box moves along y, then x, then z; each axis stops at the first solid
//! block face in its way, so the other axes keep sliding along walls. The box
//! never turns, so it never catches on block corners.

use crate::Blocks;

/// How far inside a face still counts as touching, not overlapping. Far below
/// a voxel, far above the rounding error of a position anywhere in the world.
const TOUCH: f64 = 1e-6;

/// An axis-aligned box in blocks.
#[derive(Clone, Copy)]
pub(crate) struct Hitbox {
    pub low: [f64; 3],
    pub high: [f64; 3],
}

/// Moves the box by `offset`, as far as the blocks allow. Returns the moved
/// box and, per axis, whether a block stopped it.
pub(crate) fn slide(mut hitbox: Hitbox, offset: [f64; 3], blocks: &impl Blocks) -> (Hitbox, [bool; 3]) {
    let mut blocked = [false; 3];
    for axis in [1, 0, 2] {
        let moved = clip(&hitbox, axis, offset[axis], blocks);
        blocked[axis] = moved != offset[axis];
        hitbox.low[axis] += moved;
        hitbox.high[axis] += moved;
    }
    (hitbox, blocked)
}

/// How far the box can move along one axis before its leading face meets a
/// solid block.
fn clip(hitbox: &Hitbox, axis: usize, distance: f64, blocks: &impl Blocks) -> f64 {
    if distance > 0.0 {
        let face = hitbox.high[axis];
        let first = cell(face - TOUCH) + 1;
        let last = cell(face + distance - TOUCH);
        for layer in first..=last {
            if layer_is_solid(hitbox, axis, layer, blocks) {
                return (f64::from(layer) - face).max(0.0);
            }
        }
    } else if distance < 0.0 {
        let face = hitbox.low[axis];
        let first = cell(face + TOUCH) - 1;
        let last = cell(face + distance + TOUCH);
        for layer in (last..=first).rev() {
            if layer_is_solid(hitbox, axis, layer, blocks) {
                return (f64::from(layer + 1) - face).min(0.0);
            }
        }
    }
    distance
}

/// Whether any solid block in one layer along `axis` overlaps the box's cross-section.
fn layer_is_solid(hitbox: &Hitbox, axis: usize, layer: i32, blocks: &impl Blocks) -> bool {
    let (a, b) = ((axis + 1) % 3, (axis + 2) % 3);
    let span = |other: usize| cell(hitbox.low[other] + TOUCH)..=cell(hitbox.high[other] - TOUCH);
    span(a).any(|first| {
        span(b).any(|second| {
            let mut block = [0; 3];
            block[axis] = layer;
            block[a] = first;
            block[b] = second;
            blocks.is_solid(block)
        })
    })
}

/// The block a coordinate falls in.
fn cell(coordinate: f64) -> i32 {
    coordinate.floor() as i32
}
