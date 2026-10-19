//! Shared fluid corner heights in a section's padded coordinates.

use content::FluidState;

use crate::section::PADDED_SIDE;

#[derive(Clone, Copy, Debug)]
pub enum FluidSurfaceCell {
    Air,
    Same(FluidState),
    Other,
}

enum Contribution { Skip, Full, Height(f32) }

/// Four top corners, indexed by x then z. `sample` distinguishes this fluid's
/// family from every other block, in the section's 0..17 padded coordinates.
pub fn fluid_corner_heights(block: [i32; 3], sample: impl Fn([i32; 3]) -> FluidSurfaceCell) -> [[f32; 2]; 2] {
    let own = cell_height(block, &sample).unwrap_or(1.0);
    std::array::from_fn(|dx| std::array::from_fn(|dz| corner_height(block, [dx as i32, dz as i32], &sample).unwrap_or(own)))
}

fn corner_height(block: [i32; 3], [dx, dz]: [i32; 2], sample: &impl Fn([i32; 3]) -> FluidSurfaceCell) -> Option<f32> {
    let (mut total, mut count) = (0.0, 0.0);
    for x in [block[0] + dx - 1, block[0] + dx] {
        for z in [block[2] + dz - 1, block[2] + dz] {
            match contribution([x, block[1], z], sample) {
                Contribution::Skip => {}
                Contribution::Full => return Some(1.0),
                Contribution::Height(height) => { total += height; count += 1.0; }
            }
        }
    }
    (count > 0.0).then(|| total / count)
}

fn contribution(cell: [i32; 3], sample: &impl Fn([i32; 3]) -> FluidSurfaceCell) -> Contribution {
    if fluid_padded_edge(cell) { return Contribution::Skip; }
    match sample(cell) {
        // Only fluid with more of itself above fills the corner, never a block that water rests on.
        FluidSurfaceCell::Same(_) if matches!(sample([cell[0], cell[1] + 1, cell[2]]), FluidSurfaceCell::Same(_)) => Contribution::Full,
        FluidSurfaceCell::Same(state) => Contribution::Height(state.height()),
        FluidSurfaceCell::Air => Contribution::Height(0.0),
        FluidSurfaceCell::Other => Contribution::Skip,
    }
}

fn cell_height(cell: [i32; 3], sample: &impl Fn([i32; 3]) -> FluidSurfaceCell) -> Option<f32> {
    let FluidSurfaceCell::Same(state) = sample(cell) else { return None; };
    let covered = matches!(sample([cell[0], cell[1] + 1, cell[2]]), FluidSurfaceCell::Same(_));
    Some(if covered { 1.0 } else { state.height() })
}

/// Two or more coordinates on a section's border: no neighbor copies populate
/// those edges and corners in the detailed terrain's padded input.
pub fn fluid_padded_edge(cell: [i32; 3]) -> bool {
    let last = PADDED_SIDE as i32 - 1;
    cell.iter().filter(|&&coordinate| coordinate == 0 || coordinate == last).count() >= 2
}
