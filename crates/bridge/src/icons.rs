//! Icons for the game's screens (`definitions/icons/`): their pixels by ID,
//! the icon each weather type shows, and the icons beside a world's clock,
//! temperature, humidity and wind.

use content::ContentId;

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
    icon_text(content.weather_type(&unsafe { text(&weather_type) }).and_then(|weather| weather.icon.as_ref()))
}

/// The icons screens show beside a world's time of day, temperature, humidity and wind.
#[repr(C)]
pub struct VtWorldIcons {
    /// Its `sky.clock_icon`, or empty when the world has no sky.
    clock: VtText,
    /// Its `weather.temperature_icon`, `humidity_icon` and `wind_icon`, each empty when the world has no weather.
    temperature: VtText,
    humidity: VtText,
    wind: VtText,
}

/// The icons world type `world_type` shows beside its clock, temperature,
/// humidity and wind, all empty when there is no such world type. They live as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live and `world_type` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_world_icons(gameplay: *const VtGameplay, world_type: VtText) -> VtWorldIcons {
    let world = unsafe { &*gameplay }.content.world_type(&unsafe { text(&world_type) });
    let weather = world.and_then(|world| world.weather.as_ref());
    VtWorldIcons {
        clock: icon_text(world.and_then(|world| world.sky.as_ref()).map(|sky| &sky.clock_icon)),
        temperature: icon_text(weather.map(|weather| &weather.temperature_icon)),
        humidity: icon_text(weather.map(|weather| &weather.humidity_icon)),
        wind: icon_text(weather.map(|weather| &weather.wind_icon)),
    }
}

/// An icon ID as a text borrowed from the content, or an empty text for none.
fn icon_text(icon: Option<&ContentId>) -> VtText {
    let icon = icon.map_or("", |icon| icon.as_str());
    VtText { data: icon.as_ptr(), length: icon.len() }
}
