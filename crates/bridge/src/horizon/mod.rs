//! Far terrain (`crates/horizon`, after Voxy) for the game: the world generator of its world, the
//! tiles it builds, and which tiles a camera wants.

mod select;
mod tiles;

use std::ffi::{CString, c_char};
use std::ptr;

use horizon::Horizon;

use crate::VtTerrain;

pub struct VtHorizon(Horizon);

#[repr(C)]
pub struct VtHorizonInfo {
    half_size: i32,
    height: i32,
    sea_level: i32,
}

/// # Safety
/// The terrain must be live for this call. `error` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_new(terrain: *const VtTerrain, seed: u64, error: *mut *mut c_char) -> *mut VtHorizon {
    let terrain = unsafe { &*terrain };
    match terrain.generation.plan(seed) {
        Ok(plan) => Box::into_raw(Box::new(VtHorizon(Horizon::with_plan(&terrain.generation.content, &terrain.generation.entries, plan, &terrain.mesher)))),
        Err(reason) => {
            let message = CString::new(reason.replace('\0', " ")).expect("null bytes removed");
            unsafe { *error = message.into_raw(); }
            ptr::null_mut()
        }
    }
}

include!(concat!(env!("OUT_DIR"), "/generator_hash.rs"));

/// Changes whenever the code far tiles come from changes, so cached tiles of older code are not reused.
#[unsafe(no_mangle)]
pub extern "C" fn vt_horizon_generator_hash() -> u64 {
    GENERATOR_HASH
}

/// # Safety
/// `horizon` must be live and unused after this call.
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
    VtHorizonInfo { half_size: horizon.half_size() as i32, height: horizon.height(), sea_level: horizon.sea_level() }
}
