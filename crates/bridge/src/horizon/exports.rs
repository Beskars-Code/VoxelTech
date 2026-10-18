//! Synchronous owned C results. Inputs stay borrowed throughout validation, reduction and meshing.

use std::ffi::c_void;

use super::abi::*;
use super::boundary;
use super::cancel::{Cancellation, Poll};
use super::faces;
use super::volume::{self, Tile};
use super::VtHorizon;

struct OwnedVolume { offsets: [u32; 226], runs: Vec<VtHorizonRun> }

/// # Safety
/// `horizon` is live. Excludes allocator bookkeeping, process/thread stacks and caller-owned buffers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_rust_work_bytes(horizon: *const VtHorizon, max_runs: usize, max_faces: usize, section_count: usize) -> u64 {
    let Some(horizon) = (unsafe { boundary::array(horizon, 1) }).and_then(|horizons| horizons.first()) else { return u64::MAX; };
    super::work::bytes(&horizon.0, max_runs, max_faces, section_count).unwrap_or(u64::MAX)
}

fn owned_volume(tile: Tile, height: i32, cancellation: &Cancellation) -> Option<VtHorizonOwnedVolume> {
    let mut owner = Box::new(OwnedVolume { offsets: [0; 226], runs: Vec::new() });
    let key = tile.key;
    let provenance = boundary::provenance_number(tile.provenance);
    for (line, column) in tile.columns.into_iter().enumerate() {
        for run in column {
            cancellation.check()?;
            owner.runs.push(VtHorizonRun { bottom: run.bottom as u16, top: run.top as u16, number: run.state.number,
                part: run.state.part, facing: run.state.facing.number(), reserved: 0 });
        }
        owner.offsets[line + 1] = owner.runs.len() as u32;
    }
    let volume = VtHorizonVolumeView { tile_x: key.x, tile_z: key.z, level: u32::from(key.level), height: height as u32,
        provenance, column_offsets: owner.offsets.as_ptr(), runs: owner.runs.as_ptr(), run_count: owner.runs.len() };
    cancellation.check()?;
    Some(VtHorizonOwnedVolume { volume, owner: Box::into_raw(owner).cast() })
}

unsafe fn build(horizon: *const VtHorizon, request: *const VtHorizonSourceRequest, cancellation: &Cancellation) -> Option<VtHorizonOwnedVolume> {
    let horizon = &unsafe { boundary::array(horizon, 1) }?.first()?.0;
    let request = unsafe { boundary::array(request, 1) }?.first()?;
    let key = boundary::key(request.tile_x, request.tile_z, request.level)?;
    if request.max_runs < 225 { return None; }
    super::work::query_limits(request.max_runs)?;
    let sections = unsafe { boundary::sections(request.sections, request.section_count, horizon.height, request.max_runs, cancellation) }?;
    let tile = if request.children.is_null() {
        volume::build(&horizon.plan, key, &sections, horizon.half_size, request.max_runs, cancellation)?
    } else {
        let children = unsafe { boundary::children(request.children, key, horizon.height, request.max_runs, cancellation) }?;
        volume::reduce(key, [&children[0], &children[1], &children[2], &children[3]], horizon.half_size, horizon.height, request.max_runs, cancellation)?
    };
    cancellation.check()?;
    owned_volume(tile, horizon.height, cancellation)
}

/// # Safety
/// All request arrays and the cancellation context must remain valid for this call; output is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_build_source(horizon: *const VtHorizon, request: *const VtHorizonSourceRequest, cancelled: Option<Poll>, context: *const c_void, output: *mut VtHorizonOwnedVolume) -> bool {
    if output.is_null() || !output.is_aligned() { return false; }
    unsafe { output.write(std::mem::zeroed()); }
    let cancellation = Cancellation { poll: cancelled, context };
    if cancellation.check().is_none() { return false; }
    let Some(volume) = (unsafe { build(horizon, request, &cancellation) }) else { return false; };
    unsafe { output.write(volume); }
    true
}

unsafe fn mesh(horizon: *const VtHorizon, request: *const VtHorizonMeshRequest, cancellation: &Cancellation) -> Option<VtHorizonOwnedFaces> {
    let horizon = &unsafe { boundary::array(horizon, 1) }?.first()?.0;
    let request = unsafe { boundary::array(request, 1) }?.first()?;
    let view = unsafe { boundary::volume(&request.volume, horizon.height, 225 * horizon.height as usize, cancellation) }?;
    let owner = Box::new(faces::mesh(&view, &horizon.mesher, horizon.height, request.max_faces, cancellation)?);
    cancellation.check()?;
    let result = VtHorizonOwnedFaces {
        solid: owner.solid.as_ptr(), solid_count: owner.solid.len(),
        cutout: owner.cutout.as_ptr(), cutout_count: owner.cutout.len(),
        water: owner.water.as_ptr(), water_count: owner.water.len(),
        min_height: owner.bounds[0], max_height: owner.bounds[1], coarsening_error: owner.error, flags: owner.flags,
        owner: Box::into_raw(owner).cast(),
    };
    Some(result)
}

/// # Safety
/// All request arrays and the cancellation context must remain valid for this call; output is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_mesh_volume(horizon: *const VtHorizon, request: *const VtHorizonMeshRequest, cancelled: Option<Poll>, context: *const c_void, output: *mut VtHorizonOwnedFaces) -> bool {
    if output.is_null() || !output.is_aligned() { return false; }
    unsafe { output.write(std::mem::zeroed()); }
    let cancellation = Cancellation { poll: cancelled, context };
    if cancellation.check().is_none() { return false; }
    let Some(faces) = (unsafe { mesh(horizon, request, &cancellation) }) else { return false; };
    unsafe { output.write(faces); }
    true
}

/// # Safety
/// `volume` is an unfreed result of vt_horizon_build_source, and is released exactly once.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_free_volume(volume: VtHorizonOwnedVolume) {
    if !volume.owner.is_null() { drop(unsafe { Box::from_raw(volume.owner.cast::<OwnedVolume>()) }); }
}

/// # Safety
/// `faces` is an unfreed result of vt_horizon_mesh_volume, and is released exactly once.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_free_faces(faces: VtHorizonOwnedFaces) {
    if !faces.owner.is_null() { drop(unsafe { Box::from_raw(faces.owner.cast::<faces::Mesh>()) }); }
}
