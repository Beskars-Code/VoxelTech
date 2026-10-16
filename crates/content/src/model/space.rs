//! Positions inside a voxel model: a block's 31-cube, or a creature part of any
//! size. `x` grows east, `y` grows up, `z` grows south.

use serde::Deserialize;

/// Voxels along each side of a block. Odd, so every block has a center voxel.
pub const VOXELS_PER_SIDE: usize = 31;

/// The size of every block model.
pub(crate) const BLOCK_SIZE: Size = [VOXELS_PER_SIDE; 3];

/// The largest model side, so every corner fits in a `u8`.
pub(crate) const LARGEST_SIDE: usize = 255;

pub(crate) type Voxel = [usize; 3];

/// Voxels along x, y and z.
pub(crate) type Size = [usize; 3];

/// A box of voxels, both corners included.
#[derive(Clone, Copy)]
pub(crate) struct Region {
    from: [u8; 3],
    to: [u8; 3],
}

impl Region {
    /// Every voxel of a model of this size.
    pub(crate) fn whole(size: Size) -> Region {
        Region { from: [0; 3], to: size.map(|side| (side - 1) as u8) }
    }

    pub(crate) fn checked(from: [u8; 3], to: [u8; 3], size: Size) -> Result<Self, String> {
        let last = size.map(|side| side - 1);
        if (0..3).any(|axis| usize::from(to[axis]) > last[axis] || usize::from(from[axis]) > last[axis]) {
            return Err(format!("corners must be between [0, 0, 0] and {last:?}, found from {from:?} to {to:?}"));
        }
        if (0..3).any(|axis| from[axis] > to[axis]) {
            return Err(format!("'from' {from:?} must not be past 'to' {to:?} on any axis"));
        }
        Ok(Self { from, to })
    }

    pub(crate) fn voxels(self) -> impl Iterator<Item = Voxel> {
        let range = move |axis: usize| self.from[axis] as usize..=self.to[axis] as usize;
        range(2).flat_map(move |z| range(1).flat_map(move |y| range(0).map(move |x| [x, y, z])))
    }
}

/// One side of the block.
#[derive(Clone, Copy, Deserialize)]
#[serde(rename_all = "lowercase")]
pub(crate) enum Face {
    Top,
    Bottom,
    North,
    South,
    East,
    West,
}

impl Face {
    pub(crate) const ALL: [Face; 6] = [Face::Top, Face::Bottom, Face::North, Face::South, Face::East, Face::West];

    /// The axis this face is across from: 0 for east and west, 1 for top and bottom, 2 for north and south.
    pub(crate) fn axis(self) -> usize {
        match self {
            Face::East | Face::West => 0,
            Face::Top | Face::Bottom => 1,
            Face::North | Face::South => 2,
        }
    }

    /// How many voxels lie between this face of a model of `size` and the voxel (0 on the face itself).
    pub(crate) fn depth(self, voxel: Voxel, size: Size) -> usize {
        let axis = self.axis();
        match self {
            Face::Top | Face::South | Face::East => size[axis] - 1 - voxel[axis],
            Face::Bottom | Face::North | Face::West => voxel[axis],
        }
    }

    /// The voxel's position across the face, used to sample 2D patterns on it.
    pub(crate) fn across(self, [x, y, z]: Voxel) -> (f32, f32) {
        match self {
            Face::Top | Face::Bottom => (x as f32, z as f32),
            Face::North | Face::South => (x as f32, y as f32),
            Face::East | Face::West => (z as f32, y as f32),
        }
    }

    /// The outermost voxel on this face of a model of `size` at `(u, v)` across it, as `across` gives them.
    pub(crate) fn outer_voxel(self, (u, v): (usize, usize), size: Size) -> Voxel {
        let outer = match self {
            Face::Top | Face::South | Face::East => size[self.axis()] - 1,
            Face::Bottom | Face::North | Face::West => 0,
        };
        match self {
            Face::Top | Face::Bottom => [u, outer, v],
            Face::North | Face::South => [u, v, outer],
            Face::East | Face::West => [outer, v, u],
        }
    }

    /// Mixed into a step's seed so each face gets its own pattern.
    pub(crate) fn salt(self) -> u32 {
        (self as u32 + 1).wrapping_mul(0x9E37_79B9)
    }
}

/// Noise `scale` is the size of one noise cell in voxels.
pub(crate) fn check_scale(scale: f32) -> Result<(), String> {
    if scale.is_finite() && scale >= 1.0 {
        return Ok(());
    }
    Err(format!("'scale' must be at least 1, found {scale}"))
}
