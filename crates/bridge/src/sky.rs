//! Day and night for the game: the time of day and where the sun and moons stand, for one
//! world. Read-only after creation.

use std::ffi::{CString, c_char};
use std::ptr;

use ::sky::SkyPlan;

use crate::{VtDefinitionFile, VtText, parse_files, text};

pub struct VtSky(SkyPlan);

/// Directions are unit vectors in world axes: x east, y up, z south.
#[repr(C)]
pub struct VtSkyInfo {
    day_seconds: f64,
    moon_count: u32,
    /// The axis the sky turns about.
    pole: [f64; 3],
}

#[repr(C)]
pub struct VtSkyNow {
    day: i64,
    /// Share of the day since midnight (0.5 is noon).
    time: f64,
    /// Radians the sky has turned about its pole since noon.
    turn: f64,
    sun: [f64; 3],
}

#[repr(C)]
pub struct VtMoonNow {
    direction: [f64; 3],
    /// Share of its cycle since new moon (0.5 is full).
    age: f64,
    /// Share of its face the sun lights.
    lit: f64,
    /// How wide it looks, in degrees.
    size: f64,
}

/// The world type's day and night, or null: with `*error` set when it failed, or left null
/// when the world type has no sky.
///
/// # Safety
/// The file array and `world_type` must be live for this call. `error` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_sky_new(files: *const VtDefinitionFile, file_count: usize, world_type: VtText, error: *mut *mut c_char) -> *mut VtSky {
    let Some(content) = (unsafe { parse_files(files, file_count, error) }) else { return ptr::null_mut() };
    let world_type_id = unsafe { text(&world_type) };
    let Some(world_type) = content.world_type(&world_type_id) else {
        let message = CString::new(format!("no world type '{}'", world_type_id.replace('\0', " "))).expect("null bytes removed");
        unsafe { *error = message.into_raw() };
        return ptr::null_mut();
    };
    match &world_type.sky {
        Some(sky) => Box::into_raw(Box::new(VtSky(SkyPlan::new(sky)))),
        None => ptr::null_mut(),
    }
}

/// # Safety
/// `sky` must be live and not used again after this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_sky_free(sky: *mut VtSky) {
    if !sky.is_null() {
        drop(unsafe { Box::from_raw(sky) });
    }
}

/// # Safety
/// `sky` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_sky_info(sky: *const VtSky) -> VtSkyInfo {
    let plan = unsafe { &(*sky).0 };
    VtSkyInfo { day_seconds: plan.day_seconds(), moon_count: plan.moon_count() as u32, pole: plan.pole() }
}

/// The sky at `utc` (seconds since the Unix epoch) with the server's clock offset in seconds.
///
/// # Safety
/// `sky` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_sky_now(sky: *const VtSky, utc: f64, offset: f64) -> VtSkyNow {
    let now = unsafe { &(*sky).0 }.now(utc, offset);
    VtSkyNow { day: now.day, time: now.time, turn: now.turn, sun: now.sun }
}

/// One moon at `utc` with the server's clock offset; `moon` must be below `moon_count`.
///
/// # Safety
/// `sky` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_sky_moon(sky: *const VtSky, moon: u32, utc: f64, offset: f64) -> VtMoonNow {
    let plan = unsafe { &(*sky).0 };
    let now = plan.moon(moon as usize, utc, offset);
    VtMoonNow { direction: now.direction, age: now.age, lit: now.lit, size: plan.moon_size(moon as usize) }
}
