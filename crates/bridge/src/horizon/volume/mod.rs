//! Bounded voxel-column sources. Every column covers the world's full height, including air.

mod edits;
mod reduction;
mod source;

use std::cmp::Ordering;

use content::Facing;

pub(super) use reduction::reduce;
pub(super) use source::build;

pub(super) const SIDE: usize = content::SECTION_BLOCKS as usize;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(super) struct BlockState {
    pub number: u16,
    pub part: u16,
    pub facing: Facing,
}

impl BlockState {
    pub const AIR: Self = Self { number: 0, part: 0, facing: Facing::Up };

    fn order(self) -> (u16, u16, u8) {
        (self.number, self.part, self.facing.number())
    }
}

impl Ord for BlockState {
    fn cmp(&self, other: &Self) -> Ordering {
        self.order().cmp(&other.order())
    }
}

impl PartialOrd for BlockState {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct Run {
    pub bottom: i32,
    pub top: i32,
    pub state: BlockState,
}

/// Tile coordinates and an LOD in 0..=13, checked by the boundary before source work.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(super) struct Key {
    pub x: i32,
    pub z: i32,
    pub level: u8,
}

impl Key {
    pub fn stride(self) -> i64 {
        1_i64 << self.level
    }

    fn footprint(self, line: usize) -> Footprint {
        let stride = self.stride();
        let x = (i64::from(self.x) * SIDE as i64 + (line % SIDE) as i64) * stride;
        let z = (i64::from(self.z) * SIDE as i64 + (line / SIDE) as i64) * stride;
        Footprint { min: [x, z], max: [x + stride, z + stride] }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Provenance {
    ExactLeaf,
    ReducedChildren { has_bootstrap: bool },
    SampledBootstrap,
}

impl Provenance {
    pub fn has_bootstrap(self) -> bool {
        match self {
            Self::ExactLeaf => false,
            Self::ReducedChildren { has_bootstrap } => has_bootstrap,
            Self::SampledBootstrap => true,
        }
    }
}

pub(super) struct Tile {
    pub key: Key,
    /// Fifteen by fifteen complete columns, x fastest, then z.
    pub columns: Vec<Vec<Run>>,
    pub provenance: Provenance,
}

/// Validated owned or borrowed columns; consumers never copy a complete child volume.
pub(super) trait Columns {
    fn key(&self) -> Key;
    fn provenance(&self) -> Provenance;
    fn column(&self, line: usize) -> impl Iterator<Item = Run>;
}

impl Columns for Tile {
    fn key(&self) -> Key { self.key }
    fn provenance(&self) -> Provenance { self.provenance }
    fn column(&self, line: usize) -> impl Iterator<Item = Run> { self.columns[line].iter().copied() }
}

#[derive(Clone, Copy)]
#[repr(C)]
pub struct CellFacing {
    pub cell: u16,
    pub facing: u8,
    pub reserved: u8,
}

#[derive(Clone, Copy)]
#[repr(C)]
pub struct CellPart {
    pub cell: u16,
    pub part: u16,
}

/// Boundary-checked, unique native sections. Blocks contain 15 cubed entries; sparse entries have
/// strictly increasing, unique cell indices in range, canonicalized once when the section is remembered.
pub(super) struct EditedSection<'a> {
    pub chunk_x: i32,
    pub chunk_z: i32,
    pub level: i32,
    pub blocks: &'a [u16],
    pub facings: &'a [CellFacing],
    pub parts: &'a [CellPart],
}

#[derive(Clone, Copy)]
struct Footprint {
    min: [i64; 2],
    max: [i64; 2],
}

impl Footprint {
    fn clipped(self, half_size: i32) -> Option<Self> {
        let bound = i64::from(half_size);
        let min = self.min.map(|coordinate| coordinate.max(-bound));
        let max = self.max.map(|coordinate| coordinate.min(bound));
        (min[0] < max[0] && min[1] < max[1]).then_some(Self { min, max })
    }

    fn area(self) -> u64 {
        ((self.max[0] - self.min[0]) * (self.max[1] - self.min[1])) as u64
    }
}

fn append(runs: &mut Vec<Run>, bottom: i32, top: i32, state: BlockState) {
    if let Some(previous) = runs.last_mut().filter(|previous| previous.top == bottom && previous.state == state) {
        previous.top = top;
        return;
    }
    runs.push(Run { bottom, top, state });
}
