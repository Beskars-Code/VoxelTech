//! Weather numbers, for tuning without walking around: per biome, how windy its
//! places are, how often each weather covers them, and how often it rains or
//! snows; and whether a place's precipitation value matches how often it is wet.

use content::{Content, WorldType};
use rayon::prelude::*;
use weather::{Overrides, Place, WeatherPlan};
use worldgen::generate::Palette;

/// Places sampled along each side of the square, and the square's width in blocks.
const PLACES_PER_SIDE: usize = 120;
const SPAN: f64 = 100_000.0;
/// Simulated time: one sample every `STEP` seconds for `DAYS` days.
const DAYS: f64 = 40.0;
const STEP: f64 = 3.0 * 3600.0;
/// Some time well after the epoch, so the numbers do not hinge on time zero.
const START: f64 = 1.8e9;
/// Precipitation at least this heavy counts as rain or snow.
const WET: f32 = 0.05;
/// Rain and snow fall at least this fast (blocks per second); slower precipitation (dust) drifts and is not counted.
const FALLING: f32 = 1.0;

/// What one place saw over the simulated days.
struct Seen {
    place: Place,
    /// Samples each weather type covered most of.
    dominant: Vec<u32>,
    wet: u32,
    heavy_sum: f32,
}

/// The report as console lines, or `None` when the world has no weather.
pub fn weather_report(content: &Content, world_type: &WorldType, seed: u64, palette: &Palette) -> Result<Option<Vec<String>>, String> {
    let Some(plan) = WeatherPlan::new(content, world_type, seed, palette)? else { return Ok(None) };
    let times: Vec<f64> = (0..(DAYS * 86400.0 / STEP) as usize).map(|step| START + step as f64 * STEP).collect();
    let seen: Vec<Seen> = (0..PLACES_PER_SIDE * PLACES_PER_SIDE).into_par_iter().map(|index| watch(&plan, index, &times)).collect();
    let samples = times.len() as f32;
    let mut lines = vec![format!("Weather over {DAYS} days at {} places ({} km square):", seen.len(), SPAN / 1000.0)];
    for (biome_index, biome_id) in world_type.biomes.iter().enumerate() {
        let places: Vec<&Seen> = seen.iter().filter(|seen| seen.place.biome == biome_index).collect();
        if places.is_empty() {
            continue;
        }
        let name = content.biome(biome_id.as_str()).map_or("?", |biome| biome.name.as_str());
        lines.push(biome_line(&plan, name, &places, samples));
    }
    lines.push(calibration_line(&seen, samples));
    Ok(Some(lines))
}

fn watch(plan: &WeatherPlan, index: usize, times: &[f64]) -> Seen {
    let step = SPAN / PLACES_PER_SIDE as f64;
    let (x, z) = ((index % PLACES_PER_SIDE) as f64 * step - SPAN / 2.0, (index / PLACES_PER_SIDE) as f64 * step - SPAN / 2.0);
    let place = plan.place(x, z);
    let mut seen = Seen { place, dominant: vec![0; plan.types().len()], wet: 0, heavy_sum: 0.0 };
    for &time in times {
        let sample = plan.sample(&place, x, z, time, &Overrides::default());
        seen.dominant[sample.weather] += 1;
        let falling = falling(plan, &sample.precipitation);
        if falling >= WET {
            seen.wet += 1;
            seen.heavy_sum += falling;
        }
    }
    seen
}

/// The heaviest rain or snow, from 0 to 1.
fn falling(plan: &WeatherPlan, precipitation: &[f32]) -> f32 {
    plan.precipitations().iter().zip(precipitation).filter(|(info, _)| info.fall_speed >= FALLING).map(|(_, &amount)| amount).fold(0.0, f32::max)
}

fn biome_line(plan: &WeatherPlan, name: &str, places: &[&Seen], samples: f32) -> String {
    let mut winds: Vec<f32> = places.iter().map(|seen| seen.place.wind).collect();
    winds.sort_by(f32::total_cmp);
    let percentile = |values: &[f32], percent: usize| values[(values.len() - 1) * percent / 100];
    let mut values: Vec<f32> = places.iter().map(|seen| seen.place.precipitation).collect();
    values.sort_by(f32::total_cmp);
    let total = places.len() as f32 * samples;
    let wet: u32 = places.iter().map(|seen| seen.wet).sum();
    let heavy: f32 = places.iter().map(|seen| seen.heavy_sum).sum();
    let weathers: Vec<String> = plan
        .types()
        .iter()
        .enumerate()
        .filter_map(|(kind, info)| {
            let count: u32 = places.iter().map(|seen| seen.dominant[kind]).sum();
            (count > 0).then(|| format!("{} {:.1}%", info.name, 100.0 * count as f32 / total))
        })
        .collect();
    format!(
        "  {name} ({} places): wind {:.0} km/h (p10 {:.0}, p90 {:.0}); precipitation value {:.0} (p10 {:.0}, p90 {:.0}); wet {:.1}% of the time, {:.2} heavy; {}",
        places.len(),
        winds.iter().sum::<f32>() / winds.len() as f32,
        percentile(&winds, 10),
        percentile(&winds, 90),
        values.iter().sum::<f32>() / values.len() as f32,
        percentile(&values, 10),
        percentile(&values, 90),
        100.0 * wet as f32 / total,
        if wet > 0 { heavy / wet as f32 } else { 0.0 },
        weathers.join(", "),
    )
}

/// Places grouped by precipitation value (0-9, 10-19, ...) against how often they were wet.
fn calibration_line(seen: &[Seen], samples: f32) -> String {
    let groups: Vec<String> = (0..10)
        .filter_map(|group| {
            let places: Vec<&Seen> = seen.iter().filter(|seen| ((seen.place.precipitation / 10.0).floor() as i32).min(9) == group).collect();
            if places.is_empty() {
                return None;
            }
            let wet: u32 = places.iter().map(|seen| seen.wet).sum();
            Some(format!("{}-{}: {:.0}%", group * 10, if group == 9 { 100 } else { group * 10 + 9 }, 100.0 * wet as f32 / (places.len() as f32 * samples)))
        })
        .collect();
    format!("  Wet share by precipitation value: {}", groups.join(", "))
}
