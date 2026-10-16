//! Icons for the game's screens (`definitions/icons/`): their pixels by ID,
//! and the icon each weather type shows.

use crate::gameplay::VtGameplay;
use crate::{VtText, text};

/// An icon's pixels: `width` by `height` RGBA8, row by row from the top left.
#[repr(C)]
pub struct VtIcon {
    width: u32,
    height: u32,
    /// Lives as long as the gameplay.
    rgba: *const u8,
}

/// Fills `out` with icon `id`; false when there is no such icon.
///
/// # Safety
/// `gameplay` must be live and `id` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_icon(gameplay: *const VtGameplay, id: VtText, out: *mut VtIcon) -> bool {
    let Some(icon) = unsafe { &*gameplay }.content.icon(&unsafe { text(&id) }) else {
        return false;
    };
    unsafe { *out = VtIcon { width: icon.width as u32, height: icon.height as u32, rgba: icon.rgba.as_ptr() } };
    true
}

/// The icon ID a weather type shows, or an empty text when it has none (or
/// there is no such weather type). It lives as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live and `weather_type` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_type_icon(gameplay: *const VtGameplay, weather_type: VtText) -> VtText {
    let content = &unsafe { &*gameplay }.content;
    let icon = content.weather_type(&unsafe { text(&weather_type) }).and_then(|weather| weather.icon.as_ref());
    let icon = icon.map_or("", |icon| icon.as_str());
    VtText { data: icon.as_ptr(), length: icon.len() }
}
