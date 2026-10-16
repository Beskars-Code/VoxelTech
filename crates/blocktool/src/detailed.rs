//! A block with its raised details, as voxels for a preview: the 31-cube base
//! in the middle of a box with `DETAIL_VOXELS` of room on every side, each
//! detail a column standing out of its face.

use content::{DETAIL_VOXELS, Details, Rgb, VOXELS_PER_SIDE, VoxelModel};
use picture::Voxels;

const ROOM: usize = DETAIL_VOXELS as usize;
const SIDE: usize = VOXELS_PER_SIDE;
const LAST: i32 = SIDE as i32 - 1;

pub struct DetailedBlock<'a> {
    pub base: &'a VoxelModel,
    pub details: &'a Details,
}

impl Voxels for DetailedBlock<'_> {
    fn size(&self) -> [usize; 3] {
        [SIDE + 2 * ROOM; 3]
    }

    fn color_at(&self, x: usize, y: usize, z: usize) -> Option<Rgb> {
        let position = [x, y, z].map(|coordinate| coordinate as i32 - ROOM as i32);
        let outside: Vec<usize> = (0..3).filter(|&axis| !(0..=LAST).contains(&position[axis])).collect();
        let to_base = |at: [i32; 3]| at.map(|coordinate| coordinate as usize);
        match outside.as_slice() {
            [] => self.base.color_at(x - ROOM, y - ROOM, z - ROOM),
            [axis] => self.detail_at(position, *axis, to_base),
            _ => None,
        }
    }
}

impl DetailedBlock<'_> {
    /// The detail column standing out of the face across `axis` at a point outside the cube.
    fn detail_at(&self, position: [i32; 3], axis: usize, to_base: impl Fn([i32; 3]) -> [usize; 3]) -> Option<Rgb> {
        let positive = position[axis] > LAST;
        let out = if positive { position[axis] - LAST } else { -position[axis] };
        let mut outer = position;
        outer[axis] = if positive { LAST } else { 0 };
        let outer = to_base(outer);
        let (height, color) = self.details.at(axis, positive, outer);
        if out > i32::from(height) {
            return None;
        }
        color.or_else(|| self.base.color_at(outer[0], outer[1], outer[2]))
    }
}
