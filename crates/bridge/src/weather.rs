//! The weather library for the game: places, samples and effect events for
//! one world. Everything is read-only after creation, so workers may sample
//! at the same time.

use std::ffi::{CString, c_char};
use std::ptr;

use ::weather::{Forced, Overrides, Place, WeatherPlan};
use worldgen::generate::Palette;

use crate::{VtDefinitionFile, VtPaletteEntry, VtText, parse_files, slice, text};

pub struct VtWeather(WeatherPlan);

/// Counts of the world's weather types, precipitation kinds and effects.
#[repr(C)]
pub struct VtWeatherInfo {
    sea_level: f64,
    type_count: u32,
    precipitation_count: u32,
    effect_count: u32,
}

#[repr(C)]
pub struct VtWeatherTypeInfo {
    id: VtText,
    name: VtText,
}

#[repr(C)]
pub struct VtPrecipitationInfo {
    id: VtText,
    name: VtText,
    color: [f32; 3],
    opacity: f32,
    width: f32,
    length: f32,
    fall_speed: f32,
    flutter: f32,
    wind_follow: f32,
    density: f32,
    wets: bool,
}

/// `kind` names the game code that draws it (`lightning`, `roll`); `settings` are that kind's settings as JSON.
#[repr(C)]
pub struct VtEffectInfo {
    id: VtText,
    name: VtText,
    kind: VtText,
    reach: f32,
    settings: VtText,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct VtWeatherPlace {
    biome: u32,
    temperature: f32,
    humidity: f32,
    elevation: f32,
    wind: f32,
    precipitation: f32,
}

/// The server's weather rows. `forced` is a weather type index, or -1 for none.
#[repr(C)]
pub struct VtWeatherOverrides {
    forced: i32,
    forced_until: f64,
    wind: f32,
    precipitation: f32,
}

#[repr(C)]
pub struct VtWeatherSample {
    weather: u32,
    clouds: f32,
    darkness: f32,
    fog: f32,
    fog_color: [f32; 3],
    wind_x: f32,
    wind_z: f32,
    gusts: f32,
    precipitation: [f32; content::MOST_PRECIPITATION_KINDS],
    wetness: f32,
    precipitation_value: f32,
}

#[repr(C)]
pub struct VtWeatherEvent {
    effect: u32,
    x: f64,
    z: f64,
    time: f64,
    ground: f64,
    seed: u64,
    strength: f32,
}

/// The world type's weather, or null: with `*error` set when it failed, or
/// left null when the world type has no weather.
///
/// # Safety
/// The file and palette arrays and `world_type` must be live for this call. `error` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_new(
    files: *const VtDefinitionFile,
    file_count: usize,
    palette: *const VtPaletteEntry,
    palette_count: usize,
    world_type: VtText,
    seed: u64,
    error: *mut *mut c_char,
) -> *mut VtWeather {
    let Some(content) = (unsafe { parse_files(files, file_count, error) }) else { return ptr::null_mut() };
    let entries = unsafe { slice(palette, palette_count) }.iter().map(|entry| (unsafe { text(&entry.variant) }, entry.number));
    let palette = Palette::new(entries);
    let world_type_id = unsafe { text(&world_type) };
    let plan = match content.world_type(&world_type_id) {
        Some(world_type) => WeatherPlan::new(&content, world_type, seed, &palette),
        None => Err(format!("no world type '{world_type_id}'")),
    };
    match plan {
        Ok(Some(plan)) => Box::into_raw(Box::new(VtWeather(plan))),
        Ok(None) => ptr::null_mut(),
        Err(reason) => {
            let message = CString::new(reason.replace('\0', " ")).expect("null bytes removed");
            unsafe { *error = message.into_raw() };
            ptr::null_mut()
        }
    }
}

/// # Safety
/// `weather` must be live and not used again after this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_free(weather: *mut VtWeather) {
    if !weather.is_null() {
        drop(unsafe { Box::from_raw(weather) });
    }
}

/// # Safety
/// `weather` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_info(weather: *const VtWeather) -> VtWeatherInfo {
    let plan = unsafe { &(*weather).0 };
    VtWeatherInfo {
        sea_level: plan.sea_level(),
        type_count: plan.types().len() as u32,
        precipitation_count: plan.precipitations().len() as u32,
        effect_count: plan.effects().len() as u32,
    }
}

/// Texts stay valid while `weather` lives.
///
/// # Safety
/// `weather` must be live and `index` below its type count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_type(weather: *const VtWeather, index: u32) -> VtWeatherTypeInfo {
    let kind = &unsafe { &(*weather).0 }.types()[index as usize];
    VtWeatherTypeInfo { id: borrow(&kind.id), name: borrow(&kind.name) }
}

/// Texts stay valid while `weather` lives.
///
/// # Safety
/// `weather` must be live and `index` below its precipitation count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_precipitation(weather: *const VtWeather, index: u32) -> VtPrecipitationInfo {
    let info = &unsafe { &(*weather).0 }.precipitations()[index as usize];
    VtPrecipitationInfo {
        id: borrow(&info.id),
        name: borrow(&info.name),
        color: info.color,
        opacity: info.opacity,
        width: info.width,
        length: info.length,
        fall_speed: info.fall_speed,
        flutter: info.flutter,
        wind_follow: info.wind_follow,
        density: info.density,
        wets: info.wets,
    }
}

/// Texts stay valid while `weather` lives.
///
/// # Safety
/// `weather` must be live and `index` below its effect count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_effect(weather: *const VtWeather, index: u32) -> VtEffectInfo {
    let info = &unsafe { &(*weather).0 }.effects()[index as usize];
    VtEffectInfo { id: borrow(&info.id), name: borrow(&info.name), kind: borrow(&info.kind), reach: info.reach, settings: borrow(&info.settings) }
}

/// The lasting character of the place at `(x, z)` in blocks. Costs a few microseconds; keep it.
///
/// # Safety
/// `weather` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_place(weather: *const VtWeather, x: f64, z: f64) -> VtWeatherPlace {
    let place = unsafe { &(*weather).0 }.place(x, z);
    VtWeatherPlace {
        biome: place.biome as u32,
        temperature: place.temperature,
        humidity: place.humidity,
        elevation: place.elevation,
        wind: place.wind,
        precipitation: place.precipitation,
    }
}

/// The weather at a place (from `vt_weather_place` at the same `x, z`) at UTC seconds `time`.
///
/// # Safety
/// `weather`, `place` and `overrides` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_sample(
    weather: *const VtWeather,
    place: *const VtWeatherPlace,
    x: f64,
    z: f64,
    time: f64,
    overrides: *const VtWeatherOverrides,
) -> VtWeatherSample {
    let plan = unsafe { &(*weather).0 };
    let sample = plan.sample(&to_place(unsafe { &*place }), x, z, time, &to_overrides(unsafe { &*overrides }));
    VtWeatherSample {
        weather: sample.weather as u32,
        clouds: sample.clouds,
        darkness: sample.darkness,
        fog: sample.fog,
        fog_color: sample.fog_color,
        wind_x: sample.wind[0],
        wind_z: sample.wind[1],
        gusts: sample.gusts,
        precipitation: sample.precipitation,
        wetness: sample.wetness,
        precipitation_value: sample.precipitation_value,
    }
}

/// Effects starting at UTC times in `[from, to)` within reach of `(x, z)`, by
/// start time. Writes up to `capacity` and returns how many it wrote.
///
/// # Safety
/// `weather` and `overrides` must be live; `events` must hold `capacity` entries.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_weather_events(
    weather: *const VtWeather,
    x: f64,
    z: f64,
    from: f64,
    to: f64,
    overrides: *const VtWeatherOverrides,
    events: *mut VtWeatherEvent,
    capacity: usize,
) -> usize {
    let plan = unsafe { &(*weather).0 };
    let found = plan.events(x, z, from, to, &to_overrides(unsafe { &*overrides }));
    let count = found.len().min(capacity);
    for (index, event) in found.into_iter().take(count).enumerate() {
        let out = VtWeatherEvent {
            effect: event.effect as u32,
            x: event.x,
            z: event.z,
            time: event.time,
            ground: event.ground,
            seed: event.seed,
            strength: event.strength,
        };
        unsafe { events.add(index).write(out) };
    }
    count
}

fn to_place(place: &VtWeatherPlace) -> Place {
    Place {
        biome: place.biome as usize,
        temperature: place.temperature,
        humidity: place.humidity,
        elevation: place.elevation,
        wind: place.wind,
        precipitation: place.precipitation,
    }
}

fn to_overrides(overrides: &VtWeatherOverrides) -> Overrides {
    let forced = usize::try_from(overrides.forced).ok().map(|weather| Forced { weather, until: overrides.forced_until });
    Overrides { forced, wind: overrides.wind, precipitation: overrides.precipitation }
}

/// Text borrowed from a string that outlives the caller's use.
fn borrow(text: &str) -> VtText {
    VtText { data: text.as_ptr(), length: text.len() }
}
