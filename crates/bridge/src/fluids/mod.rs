use std::collections::HashMap;

use content::{Content, FluidState};
use mesher::{FluidSurfaceCell, fluid_corner_heights};

use crate::VtTerrain;

/// A palette entry's fluid family, fill, effects and contact timing. Family zero means no fluid.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct VtFluid {
    pub family: u16,
    pub amount: u8,
    pub falling: u8,
    pub contact: u8,
    pub waterfall: u8,
    pub spacing: f32,
    pub interval: f32,
}

pub(crate) fn palette(content: &Content, entries: &[(u16, String)]) -> HashMap<u16, VtFluid> {
    let families: HashMap<&str, u16> = entries.iter().map(|(number, id)| (id.as_str(), *number)).collect();
    entries.iter().filter_map(|(number, id)| {
        let block = content.block_of(id)?;
        let fluid = block.fluid.as_ref()?;
        let state = content.variant(id)?.fluid?;
        Some((*number, VtFluid {
            family: *families.get(block.id.as_str())?,
            amount: state.amount(), falling: u8::from(state == FluidState::Falling),
            contact: u8::from(fluid.interactions.contact.is_some()),
            waterfall: u8::from(fluid.interactions.waterfall.is_some()),
            spacing: fluid.interactions.spacing, interval: fluid.interactions.interval,
        }))
    }).collect()
}

/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_fluid(terrain: *const VtTerrain, number: u16) -> VtFluid {
    unsafe { &*terrain }.fluids.get(&number).copied().unwrap_or_default()
}

/// # Safety
/// `terrain` must be live. The one-texel-per-tile RGBA data lives as long as the terrain.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_appearance_pixels(terrain: *const VtTerrain) -> *const u8 {
    unsafe { &*terrain }.mesher.atlas().appearance.as_ptr()
}

/// Four corners in x-then-z order, using exactly the detailed mesher's border rule.
/// # Safety
/// `cells` holds a 3x2x3 neighborhood (x fastest, then z, then y), `block` three world coordinates,
/// and `out` four writable floats. `terrain` is live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_fluid_heights(terrain: *const VtTerrain, cells: *const u16, block: *const i32, out: *mut f32) {
    let terrain = unsafe { &*terrain };
    let cells = unsafe { std::slice::from_raw_parts(cells, 18) };
    let world = unsafe { std::slice::from_raw_parts(block, 3) };
    let own = terrain.fluids.get(&cells[4]).copied().unwrap_or_default();
    let at: [i32; 3] = std::array::from_fn(|axis| world[axis].rem_euclid(15) + 1);
    let heights = fluid_corner_heights(at, |query| {
        let local: [usize; 3] = std::array::from_fn(|axis| (query[axis] - at[axis] + i32::from(axis != 1)) as usize);
        let number = cells[local[0] + 3 * local[2] + 9 * local[1]];
        describe(terrain, number, own.family)
    });
    unsafe { std::ptr::copy_nonoverlapping(heights.as_flattened().as_ptr(), out, 4) };
}

fn describe(terrain: &VtTerrain, number: u16, family: u16) -> FluidSurfaceCell {
    if number == 0 { return FluidSurfaceCell::Air; }
    let Some(fluid) = terrain.fluids.get(&number).filter(|fluid| fluid.family == family) else { return FluidSurfaceCell::Other };
    let state = match (fluid.falling, fluid.amount) {
        (1, _) => FluidState::Falling,
        (_, 8) => FluidState::Source,
        (_, amount) => FluidState::Flowing(amount),
    };
    FluidSurfaceCell::Same(state)
}
