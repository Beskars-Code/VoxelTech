use super::palette::Rgb;
use super::space::{Size, Voxel};
use crate::noise::{tiling_noise, value_noise};

/// A baked box of voxels: a block's 31-cube or one part of a creature. Each
/// voxel is empty or one of the model's colors.
pub struct VoxelModel {
    size: Size,
    colors: Vec<Rgb>,
    voxels: Vec<u8>,
    /// A block that tiles: its noise repeats every side, so neighbors of its kind line up.
    tiling: bool,
}

impl VoxelModel {
    pub(crate) fn empty(size: Size, colors: Vec<Rgb>) -> Self {
        Self { size, colors, voxels: vec![0; size.iter().product()], tiling: false }
    }

    /// One voxel of `color`: the shape of a plain particle (a spark).
    pub fn voxel(color: Rgb) -> Self {
        Self { size: [1; 3], colors: vec![color], voxels: vec![1], tiling: false }
    }

    pub(crate) fn tiling(mut self) -> Self {
        self.tiling = true;
        self
    }

    /// Noise in `[0, 1)` for a step at `point` (in voxels), in cells of about
    /// `scale` voxels. A tiling model rounds the cells to fit its side a whole
    /// number of times and wraps, so the pattern continues into the next block.
    pub(crate) fn noise(&self, seed: u32, point: [f32; 3], scale: f32) -> f32 {
        if !self.tiling {
            let [x, y, z] = point.map(|coordinate| coordinate / scale);
            return value_noise(seed, x, y, z);
        }
        let side = self.size[0] as f32;
        let cells = (side / scale).round().max(1.0);
        tiling_noise(seed, point.map(|coordinate| coordinate * cells / side), cells as i32)
    }

    /// Voxels along x, y and z.
    pub fn size(&self) -> [usize; 3] {
        self.size
    }

    /// The voxel's color, or `None` when it is empty or outside the model.
    pub fn color_at(&self, x: usize, y: usize, z: usize) -> Option<Rgb> {
        if x >= self.size[0] || y >= self.size[1] || z >= self.size[2] {
            return None;
        }
        let value = self.voxels[self.index([x, y, z])];
        value.checked_sub(1).map(|color| self.colors[color as usize])
    }

    /// The `count` rows (along y) starting at row `from`, as a model of their own: a bent part's piece.
    pub(crate) fn rows(&self, from: usize, count: usize) -> Self {
        let [x, _, z] = self.size;
        let mut piece = Self { size: [x, count, z], colors: self.colors.clone(), voxels: vec![0; x * count * z], tiling: self.tiling };
        for (row, depth) in (0..count).flat_map(|row| (0..z).map(move |depth| (row, depth))) {
            let source = self.index([0, from + row, depth]);
            let target = piece.index([0, row, depth]);
            piece.voxels[target..target + x].copy_from_slice(&self.voxels[source..source + x]);
        }
        piece
    }

    /// The same model with every voxel `cut` names emptied (a bent part's pointed ends).
    pub(crate) fn without(mut self, cut: impl Fn([usize; 3]) -> bool) -> Self {
        let [x, y, z] = self.size;
        for voxel in (0..y).flat_map(|row| (0..z).flat_map(move |depth| (0..x).map(move |across| [across, row, depth]))) {
            if cut(voxel) {
                let index = self.index(voxel);
                self.voxels[index] = 0;
            }
        }
        self
    }

    pub(crate) fn is_solid(&self, voxel: Voxel) -> bool {
        self.value(voxel) != 0
    }

    /// Whether a step limited to the `only` palette values (every color when empty) may repaint this voxel.
    pub(crate) fn can_repaint(&self, voxel: Voxel, only: &[u8]) -> bool {
        let current = self.value(voxel);
        current != 0 && (only.is_empty() || only.contains(&current))
    }

    /// The voxel's palette value, 0 when empty.
    pub(crate) fn value(&self, voxel: Voxel) -> u8 {
        self.voxels[self.index(voxel)]
    }

    /// Sets a voxel to a palette value, or to 0 to empty it.
    pub(crate) fn set(&mut self, voxel: Voxel, value: u8) {
        let index = self.index(voxel);
        self.voxels[index] = value;
    }

    fn index(&self, [x, y, z]: Voxel) -> usize {
        x + self.size[0] * (y + self.size[1] * z)
    }
}
