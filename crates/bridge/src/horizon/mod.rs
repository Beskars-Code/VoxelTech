//! The distant world's immutable generator and bounded tile meshes.

mod features;
mod mesh;
mod source;
mod surface;

use std::ffi::{CString, c_char};
use std::ptr;

use crate::{VtDefinitionFile, VtPaletteEntry, VtSectionMeshes, VtTerrain, parse_files, slice, text, to_vt_mesh, vt_mesh_free};
use source::{Column, GRID, Horizon};
use surface::SIDE;

pub const MAX_LEVEL: u8 = 13;

pub struct VtHorizon(Horizon);

#[repr(C)]
pub struct VtHorizonInfo {
    half_size: i32,
    height: i32,
}

#[repr(C)]
pub struct VtHorizonColumn {
    x: i32,
    z: i32,
    solid_height: i32,
    liquid_height: i32,
    solid: u16,
    liquid: u16,
}

#[repr(C)]
pub struct VtHorizonTile {
    meshes: VtSectionMeshes,
    column_tops: *const f32,
    min_height: f32,
    max_height: f32,
    coarsening_error: f32,
    flags: u32,
    owner: *mut std::ffi::c_void,
}

/// # Safety
/// The terrain, file and palette arrays must be live for this call. `error` is writable.
/// Construction is expensive and belongs on a worker, once per world.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_new(
    terrain: *const VtTerrain,
    files: *const VtDefinitionFile,
    file_count: usize,
    palette: *const VtPaletteEntry,
    palette_count: usize,
    seed: u64,
    error: *mut *mut c_char,
) -> *mut VtHorizon {
    let Some(content) = (unsafe { parse_files(files, file_count, error) }) else { return ptr::null_mut() };
    let palette = unsafe { slice(palette, palette_count) };
    let entries = palette.iter().map(|entry| (entry.number, unsafe { text(&entry.variant) })).collect();
    let terrain = unsafe { &*terrain };
    match Horizon::new(&content, entries, seed, &terrain.mesher) {
        Ok(horizon) => Box::into_raw(Box::new(VtHorizon(horizon))),
        Err(reason) => {
            let message = CString::new(reason.replace('\0', " ")).expect("null bytes removed");
            unsafe { *error = message.into_raw() };
            ptr::null_mut()
        }
    }
}

/// # Safety
/// `horizon` must be live and not used again after this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_free(horizon: *mut VtHorizon) {
    if !horizon.is_null() {
        drop(unsafe { Box::from_raw(horizon) });
    }
}

/// # Safety
/// `horizon` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_info(horizon: *const VtHorizon) -> VtHorizonInfo {
    let horizon = unsafe { &(*horizon).0 };
    VtHorizonInfo {
        half_size: horizon.half_size,
        height: horizon.height,
    }
}

/// # Safety
/// `horizon` is live. Columns remain live for this call and number at most
/// 17 * 17. Level is 0..=13. Tile coordinates index 15 * 2^level blocks.
/// The immutable horizon can be meshed by several workers simultaneously.
/// `parent_tops` is null, or points to the parent tile's 16 * 16 column tops.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_mesh(
    horizon: *const VtHorizon,
    tile_x: i32,
    tile_z: i32,
    level: u8,
    columns: *const VtHorizonColumn,
    column_count: usize,
    parent_tops: *const f32,
) -> VtHorizonTile {
    let horizon = unsafe { &(*horizon).0 };
    let columns = unsafe { slice(columns, column_count.min((GRID * GRID) as usize)) };
    let columns: Vec<_> = columns.iter().map(|s| Column {
        x: i64::from(s.x),
        z: i64::from(s.z),
        solid_height: s.solid_height,
        liquid_height: s.liquid_height,
        solid: s.solid,
        liquid: s.liquid,
    }).collect();
    let parent = (!parent_tops.is_null()).then(|| unsafe { slice(parent_tops, SIDE * SIDE) });
    let (solid, liquid, surface) = horizon.mesh(tile_x, tile_z, level.min(MAX_LEVEL), &columns, parent);
    let bounds = mesh_bounds(&solid, &liquid);
    let bounds = if bounds[0] > bounds[1] { [0.0, 0.0] } else { bounds };
    let surface = Box::new(surface);
    VtHorizonTile {
        meshes: VtSectionMeshes { solid: to_vt_mesh(solid), liquid: to_vt_mesh(liquid) },
        column_tops: surface.heights.as_ptr(),
        min_height: bounds[0], max_height: bounds[1], coarsening_error: surface.error,
        flags: u32::from(surface.shore) | (u32::from(parent.is_some()) << 1), owner: Box::into_raw(surface).cast(),
    }
}

fn mesh_bounds(solid: &mesher::MeshData, liquid: &mesher::MeshData) -> [f32; 2] {
    let mut range = [f32::MAX, -f32::MAX];
    for (point, uv) in solid.positions.iter().zip(&solid.uvs).chain(liquid.positions.iter().zip(&liquid.uvs)) {
        range[0] = range[0].min(point[1]).min(point[1] + uv[0]);
        range[1] = range[1].max(point[1]).max(point[1] + uv[0]);
    }
    range
}

/// # Safety
/// `tile` must be a live result from vt_horizon_mesh and freed exactly once.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_tile_free(tile: VtHorizonTile) {
    unsafe { vt_mesh_free(tile.meshes.solid); vt_mesh_free(tile.meshes.liquid); }
    if !tile.owner.is_null() { drop(unsafe { Box::from_raw(tile.owner.cast::<surface::Surface>()) }); }
}
