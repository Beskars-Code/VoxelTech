//! Six world-axis coverage views of one actual oriented model part, with no copied voxel model.

use content::{Facing, VOXELS_PER_SIDE, VoxelModel};

use crate::block_shape::BlockShape;
use crate::direction::Direction;
use super::coverage::{self, FaceImage};

pub(super) struct Projection<'a> {
    shape: &'a BlockShape,
    model: &'a VoxelModel,
    facing: Facing,
    offset: [i64; 3],
}

impl<'a> Projection<'a> {
    pub fn new(shape: &'a BlockShape, model: &'a VoxelModel, facing: Facing, offset: [i64; 3]) -> Self {
        Self { shape, model, facing, offset }
    }

    pub fn pixels(&self, direction: Direction) -> FaceImage {
        let last = VOXELS_PER_SIDE - 1;
        coverage::image(self.shape, |u, v| (0..VOXELS_PER_SIDE)
            .find_map(|depth| self.color(direction.cell(last - depth, u, v))))
    }

    fn color(&self, voxel: [usize; 3]) -> Option<[u8; 3]> {
        let side = VOXELS_PER_SIDE as f32;
        let point: [f32; 3] = std::array::from_fn(|axis| self.offset[axis] as f32 * side + voxel[axis] as f32 + 0.5);
        let centered = [point[0] - side * 0.5, point[1], point[2] - side * 0.5];
        let [x, y, z] = self.facing.unturn(centered);
        let source = [x + side * 0.5, y, z + side * 0.5];
        if source.iter().any(|&coordinate| coordinate < 0.0) { return None; }
        self.model.color_at(source[0].floor() as usize, source[1].floor() as usize, source[2].floor() as usize)
    }
}
