//! Building one far tile: its quads per node, owned by Rust until `vt_horizon_free_tile`.

use std::ffi::c_void;

use horizon::{BUCKETS, EditedSection, NodeMesh, Quad, Surface, TileKey};

use super::VtHorizon;
use crate::slice;

/// Blocks in one section.
const SECTION_BLOCKS: usize = 15 * 15 * 15;

/// A section players edited: 3375 palette numbers, x fastest, then z, then y.
#[repr(C)]
pub struct VtHorizonEditedSection {
    chunk_x: i32,
    chunk_z: i32,
    level: i32,
    blocks: *const u16,
    facings: *const u8,
    parts: *const u16,
}

/// One node's quads (`horizon::Quad`, 8 bytes each) by bucket: `counts[0]` of bucket 0 first, and so on.
#[repr(C)]
pub struct VtHorizonNode {
    node: i32,
    low: i32,
    high: i32,
    counts: [u32; BUCKETS],
    quads: *const Quad,
    quad_count: usize,
    surfaces: *const Surface,
    surface_count: usize,
}

#[repr(C)]
pub struct VtHorizonTile {
    nodes: *const VtHorizonNode,
    node_count: usize,
    owner: *mut c_void,
    detail_error: i32,
    reserved: u32,
}

struct OwnedTile {
    meshes: Vec<NodeMesh>,
    nodes: Vec<VtHorizonNode>,
}

pub type VtHorizonCancelled = unsafe extern "C" fn(*const c_void) -> bool;

/// Builds the tile at `level`, `x`, `z`, reading at most `samples` by `samples` generator columns per cell and, in a
/// coarse cell, the top of `surface_samples` by `surface_samples` more (1 reads none), with the edited sections it
/// touches. False when `cancelled` said so midway (output zeroed).
///
/// # Safety
/// The horizon, sections (each with 3375 blocks) and context stay valid for this call; `output` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_build(horizon: *const VtHorizon, level: u8, x: i32, z: i32, sections: *const VtHorizonEditedSection, section_count: usize, samples: u32, surface_samples: u32, cancelled: Option<VtHorizonCancelled>, context: *const c_void, output: *mut VtHorizonTile) -> bool {
    unsafe { output.write(VtHorizonTile { nodes: std::ptr::null(), node_count: 0, owner: std::ptr::null_mut(), detail_error: 0, reserved: 0 }) };
    let horizon = unsafe { &(*horizon).0 };
    if level > horizon::MAX_LEVEL {
        return false;
    }
    let edits: Vec<EditedSection> = unsafe { slice(sections, section_count) }
        .iter()
        .map(|section| EditedSection {
            chunk_x: section.chunk_x, chunk_z: section.chunk_z, level: section.level,
            blocks: unsafe { slice(section.blocks, SECTION_BLOCKS) },
            facings: unsafe { slice(section.facings, if section.facings.is_null() { 0 } else { SECTION_BLOCKS }) },
            parts: unsafe { slice(section.parts, if section.parts.is_null() { 0 } else { SECTION_BLOCKS }) },
        })
        .collect();
    let stop = || cancelled.is_some_and(|poll| unsafe { poll(context) });
    let Some(mesh) = horizon.build(TileKey { level, x, z }, &edits, samples, surface_samples, &stop) else { return false };
    let mut owner = Box::new(OwnedTile { meshes: mesh.nodes, nodes: Vec::new() });
    owner.nodes = owner
        .meshes
        .iter()
        .map(|node| VtHorizonNode { node: node.node, low: node.heights[0], high: node.heights[1], counts: node.counts, quads: node.quads.as_ptr(), quad_count: node.quads.len(), surfaces: node.surfaces.as_ptr(), surface_count: node.surfaces.len() })
        .collect();
    let tile = VtHorizonTile { nodes: owner.nodes.as_ptr(), node_count: owner.nodes.len(), owner: Box::into_raw(owner).cast(), detail_error: mesh.detail_error, reserved: 0 };
    unsafe { output.write(tile) };
    true
}

/// # Safety
/// `tile` came from `vt_horizon_build` and is freed once.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_free_tile(tile: VtHorizonTile) {
    if !tile.owner.is_null() {
        drop(unsafe { Box::from_raw(tile.owner.cast::<OwnedTile>()) });
    }
}

const _: () = {
    assert!(size_of::<Quad>() == 8);
    assert!(size_of::<VtHorizonEditedSection>() == 40);
    assert!(size_of::<Surface>() == 16);
    assert!(size_of::<VtHorizonNode>() == 72);
    assert!(std::mem::offset_of!(VtHorizonNode, quads) == 40);
    assert!(size_of::<VtHorizonTile>() == 32);
};
