//! Closed cuboid surfaces from complete material runs. No height samples make geometry.

mod exposure;
mod merge;
mod summary;

use mesher::{CoarseClass, CoarseFace, Mesher};

use super::abi::VtHorizonFace;
use super::cancel::Cancellation;
use super::volume::{BlockState, Columns, SIDE};
use merge::Groups;

pub(super) struct Mesh {
    pub solid: Vec<VtHorizonFace>,
    pub cutout: Vec<VtHorizonFace>,
    pub water: Vec<VtHorizonFace>,
    pub bounds: [f32; 2],
    pub error: f32,
    pub flags: u32,
    limit: usize,
}

/// Style includes source identity so a merge cannot erase facing, part, material or lighting changes.
#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
struct Style { state: BlockState, tile: u16, class: u8, sky: u8, glow: u8 }

impl Style {
    fn new(state: BlockState, profile: CoarseFace, sky: u8) -> Self {
        let class = match profile.class { CoarseClass::Opaque => 0, CoarseClass::Cutout => 1, CoarseClass::Liquid => 2 };
        Self { state, tile: profile.tile, class, sky, glow: profile.glow }
    }
}

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
struct FaceKey { face: u8, plane: u16, style: Style }

#[derive(Clone, Copy)]
struct Rect { key: FaceKey, u: u16, v: u16, width: u16, height: u16 }

pub(super) fn work_bytes(max_faces: usize) -> Option<u64> {
    if max_faces == 0 { return Some(0); }
    // Capacity-11 B-trees have at least five keys per non-root node. Charging 768B
    // group nodes, 256B endpoint nodes and 576B pending nodes covers the layouts below.
    // <=F groups and <=2F endpoints plus output Vec growth/reallocation fit 512F+16KiB.
    u64::try_from(max_faces).ok()?.checked_mul(512)?.checked_add(16 * 1024)
}

const _: () = {
    assert!(size_of::<FaceKey>() <= 16);
    assert!(size_of::<Rect>() <= 24);
    assert!(size_of::<VtHorizonFace>() == 16);
};

impl Rect {
    fn position(self) -> (u16, u16, u16) {
        match self.key.face / 2 { 0 => (self.key.plane, self.u, self.v), 1 => (self.u, self.v, self.key.plane), _ => (self.u, self.key.plane, self.v) }
    }

    fn bounds(self) -> [f32; 2] {
        let y = self.position().2;
        let top = if self.key.face / 2 == 1 { y } else { y + self.height };
        [f32::from(y), f32::from(top)]
    }

    fn packed(self) -> VtHorizonFace {
        let (x, z, y) = self.position();
        let style = self.key.style;
        let alpha = if style.class == 1 { style.glow } else { 255 };
        VtHorizonFace {
            origin: u32::from(x) | (u32::from(z) << 8) | (u32::from(self.key.face) << 16) | (u32::from(style.sky) << 24),
            extent: u32::from(self.width) | (u32::from(self.height) << 16),
            height_and_tile: u32::from(y) | (u32::from(style.tile) << 16),
            color: 0x00ff_ffff | (u32::from(alpha) << 24),
        }
    }
}

pub(super) fn mesh(source: &impl Columns, mesher: &Mesher, height: i32, max_faces: usize, cancellation: &Cancellation) -> Option<Mesh> {
    let mut groups = Groups::new(max_faces);
    for line in 0..SIDE * SIDE {
        cancellation.check()?;
        exposure::column(&mut groups, source, mesher, line, height, cancellation)?;
    }
    let mut mesh = Mesh { solid: Vec::new(), cutout: Vec::new(), water: Vec::new(), bounds: [f32::MAX, -f32::MAX], error: 0.0, flags: 0, limit: max_faces };
    groups.emit(&mut mesh, cancellation)?;
    summary::apply(&mut mesh, source, mesher, cancellation)?;
    Some(mesh)
}

impl Mesh {
    fn push(&mut self, rect: Rect) -> Option<()> {
        if self.solid.len() + self.cutout.len() + self.water.len() == self.limit { return None; }
        let [bottom, top] = rect.bounds();
        self.bounds[0] = self.bounds[0].min(bottom);
        self.bounds[1] = self.bounds[1].max(top);
        let packed = rect.packed();
        match rect.key.style.class { 0 => self.solid.push(packed), 1 => self.cutout.push(packed), _ => self.water.push(packed) }
        Some(())
    }
}

fn profile(mesher: &Mesher, state: BlockState, face: u8) -> Option<CoarseFace> {
    if state.number == 0 { return None; }
    mesher.coarse_face(state.number, state.part, state.facing, face)
}

fn visible(mesher: &Mesher, own: CoarseFace, other: BlockState, face: u8) -> bool {
    let Some(other) = profile(mesher, other, face ^ 1) else { return true; };
    if own.class == CoarseClass::Liquid && other.class == CoarseClass::Liquid { return false; }
    !other.occludes
}
