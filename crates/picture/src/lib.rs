//! Draws voxels into pixels with an orthographic view, tracing each voxel
//! exactly: blocktool's previews, the game's pictures of creatures, and item
//! icons (`item_icon`). A creature is drawn as a `Figure`, its parts placed in one box,
//! or as a `PosedFigure`, its parts turned the way its animation places them.

mod figure;
mod icon;
mod posed;
mod view;

use content::{Rgb, VoxelModel};

pub use figure::Figure;
pub use icon::{item_icon, item_icon_frames};
pub use posed::{Ground, PosedFigure};

use view::{Hit, Vec3, View};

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
    let center = voxels.size().map(|side| side as f32 / 2.0);
    View::new(direction, center, half_extent).trace_all(voxels, pixels).into_iter().map(|hit| hit.map(shade)).collect()
}

/// Simple light from above, so each face reads at a different brightness.
fn shade(hit: Hit) -> Rgb {
    let mut normal = [0.0; 3];
    normal[hit.axis] = hit.sign as f32;
    shade_facing(hit.color, normal)
}

/// `color` on a face whose outward normal is `normal` (a unit vector).
fn shade_facing(color: Rgb, normal: Vec3) -> Rgb {
    let brightness = 0.7 + 0.3 * view::dot(LIGHT, normal).max(-0.5);
    color.map(|channel| (channel as f32 * brightness).clamp(0.0, 255.0) as u8)
}
