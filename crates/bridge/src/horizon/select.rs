//! Which far tiles a camera wants (`horizon::select`), owned by Rust until `vt_horizon_free_selection`.

use std::ffi::c_void;

use horizon::{Horizon, Planet, TileKey, TileMetadata, View, select_with_metadata};

use super::VtHorizon;

/// Blocks: x east, y up, z south. `planet_radius` 0 keeps the world flat; `flat` is how far it stays flat.
#[repr(C)]
pub struct VtHorizonView {
    camera: [f64; 3],
    range: f64,
    scale: f64,
    pixel_error: f64,
    planet_radius: f64,
    flat: f64,
}

/// One wanted tile; `split` when the camera wants its four children instead.
#[repr(C)]
pub struct VtHorizonWanted {
    x: i32,
    z: i32,
    level: u8,
    split: u8,
    reserved: [u8; 2],
}

#[repr(C)]
pub struct VtHorizonSelection {
    tiles: *const VtHorizonWanted,
    count: usize,
    owner: *mut c_void,
}

/// Writes a built tile's lowest and highest block and observed detail error into `heights` (three values), or false when the
/// tile is not built.
pub type VtHorizonHeights = unsafe extern "C" fn(context: *const c_void, level: u8, x: i32, z: i32, heights: *mut i32) -> bool;

/// # Safety
/// The horizon, view and context stay valid for this call; `heights` is called on this thread only.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_select(horizon: *const VtHorizon, view: *const VtHorizonView, heights: VtHorizonHeights, context: *const c_void) -> VtHorizonSelection {
    let horizon = unsafe { &(*horizon).0 };
    let view = to_view(horizon, unsafe { &*view });
    let known = |key: TileKey| {
        let mut span = [0i32; 3];
        unsafe { heights(context, key.level, key.x, key.z, span.as_mut_ptr()) }
            .then_some(TileMetadata { heights: [span[0], span[1]], detail_error: span[2] })
    };
    let tiles: Box<[VtHorizonWanted]> = select_with_metadata(&view, horizon.half_size(), horizon.height(), &known)
        .into_iter()
        .map(|wanted| VtHorizonWanted { x: wanted.key.x, z: wanted.key.z, level: wanted.key.level, split: u8::from(wanted.split), reserved: [0; 2] })
        .collect();
    let count = tiles.len();
    let owner = Box::into_raw(Box::new(tiles));
    VtHorizonSelection { tiles: unsafe { (*owner).as_ptr() }, count, owner: owner.cast() }
}

/// # Safety
/// The horizon and view stay valid for this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_reach(horizon: *const VtHorizon, view: *const VtHorizonView) -> f64 {
    let horizon = unsafe { &(*horizon).0 };
    to_view(horizon, unsafe { &*view }).reach(horizon.half_size())
}

fn to_view(horizon: &Horizon, view: &VtHorizonView) -> View {
    View {
        camera: view.camera,
        range: view.range,
        scale: view.scale,
        pixel_error: view.pixel_error,
        planet: Planet { radius: view.planet_radius, flat: view.flat, sea_level: f64::from(horizon.sea_level()) },
    }
}

/// # Safety
/// `selection` came from `vt_horizon_select` and is freed once.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_horizon_free_selection(selection: VtHorizonSelection) {
    if !selection.owner.is_null() {
        drop(unsafe { Box::from_raw(selection.owner.cast::<Box<[VtHorizonWanted]>>()) });
    }
}

const _: () = {
    assert!(size_of::<VtHorizonView>() == 64);
    assert!(size_of::<VtHorizonWanted>() == 12);
    assert!(size_of::<VtHorizonSelection>() == 24);
};
