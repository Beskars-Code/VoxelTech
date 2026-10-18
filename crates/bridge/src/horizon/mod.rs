//! Distant terrain uses complete voxel-column sources and compact, textured cuboid faces.

mod abi;
mod boundary;
mod cancel;
mod exports;
mod faces;
mod source;
mod volume;
mod work;

use std::ffi::{CString, c_char};
use std::ptr;
use std::sync::Arc;

use crate::{VtDefinitionFile, VtPaletteEntry, VtTerrain, parse_files, slice, text};
use source::Horizon;

pub const MAX_LEVEL: u8 = 13;

pub struct VtHorizon(Horizon);

#[repr(C)]
pub struct VtHorizonInfo { half_size: i32, height: i32 }

/// # Safety
/// The terrain, files and palette must be live for this call. `error` is writable.
/// The horizon retains the immutable mesher, so terrain may subsequently be freed independently.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_new(terrain: *const VtTerrain, files: *const VtDefinitionFile, file_count: usize, palette: *const VtPaletteEntry, palette_count: usize, seed: u64, error: *mut *mut c_char) -> *mut VtHorizon {
    let Some(content) = (unsafe { parse_files(files, file_count, error) }) else { return ptr::null_mut(); };
    let palette = unsafe { slice(palette, palette_count) };
    let entries = palette.iter().map(|entry| (entry.number, unsafe { text(&entry.variant) })).collect();
    let terrain = unsafe { &*terrain };
    match Horizon::new(&content, entries, seed, Arc::clone(&terrain.mesher)) {
        Ok(horizon) => Box::into_raw(Box::new(VtHorizon(horizon))),
        Err(reason) => {
            let message = CString::new(reason.replace('\0', " ")).expect("null bytes removed");
            unsafe { *error = message.into_raw(); }
            ptr::null_mut()
        }
    }
}

include!(concat!(env!("OUT_DIR"), "/generator_hash.rs"));

#[unsafe(no_mangle)]
pub extern "C" fn vt_horizon_generator_hash() -> u64 { GENERATOR_HASH }

/// # Safety
/// `horizon` must be live and unused after this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_free(horizon: *mut VtHorizon) {
    if !horizon.is_null() { drop(unsafe { Box::from_raw(horizon) }); }
}

/// # Safety
/// `horizon` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_info(horizon: *const VtHorizon) -> VtHorizonInfo {
    let horizon = unsafe { &(*horizon).0 };
    VtHorizonInfo { half_size: horizon.half_size, height: horizon.height }
}
