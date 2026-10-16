//! Frames an icon on its voxels' silhouette as seen from its view, so a thin
//! item (a torch, a flower) fills the square as a whole block does.

use crate::Voxels;
use crate::view::{Vec3, View, add, dot, scale};

/// The view along `direction` whose square fits the voxels' silhouette, with
/// `margin` (a share of the side) left free on each side.
pub(super) fn frame(voxels: &impl Voxels, direction: Vec3, margin: f32) -> View {
    let probe = View::new(direction, [0.0; 3], 1.0);
    let Some([left, right, bottom, top]) = silhouette(voxels, &probe) else { return probe };
    let middle = voxels.size().map(|side| side as f32 / 2.0);
    let across = add(scale(probe.right, (left + right) / 2.0), scale(probe.up, (bottom + top) / 2.0));
    let center = add(across, scale(probe.forward, dot(middle, probe.forward)));
    let half_extent = (right - left).max(top - bottom) / 2.0 / (1.0 - 2.0 * margin);
    View { center, half_extent, ..probe }
}

/// The lowest and highest right and up coordinates of the solid voxels' corners, or `None` when there are none.
fn silhouette(voxels: &impl Voxels, view: &View) -> Option<[f32; 4]> {
    let [width, height, depth] = voxels.size();
    // How far a voxel's corners reach from its middle, across and up the view.
    let reach = |axis: Vec3| axis.iter().map(|part| part.abs()).sum::<f32>() / 2.0;
    let (reach_across, reach_up) = (reach(view.right), reach(view.up));
    let cells = (0..depth).flat_map(|z| (0..height).flat_map(move |y| (0..width).map(move |x| [x, y, z])));
    cells
        .filter(|&[x, y, z]| voxels.color_at(x, y, z).is_some())
        .map(|cell| {
            let middle = cell.map(|coordinate| coordinate as f32 + 0.5);
            let (across, up) = (dot(middle, view.right), dot(middle, view.up));
            [across - reach_across, across + reach_across, up - reach_up, up + reach_up]
        })
        .reduce(|a, b| [a[0].min(b[0]), a[1].max(b[1]), a[2].min(b[2]), a[3].max(b[3])])
}
