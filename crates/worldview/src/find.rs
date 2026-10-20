//! `--find <biome>`: the dry spot of a biome nearest to spawn, a few blocks
//! above sea level, and which way the nearest sea lies from it, so a playtest can stand there (`/tp`) and
//! look at it (`-VoxelPlaytestCamera`). A biome with no shore nearby (peaks, inland forests) gives its
//! nearest dry spot at any height instead.

use worldgen::generate::{Column, WorldPlan};

use crate::sample::{Sample, View};

/// How far around spawn to look, in blocks along each side: nearby at 8-block steps first,
/// then four times wider at 32-block steps for biomes that never come close to spawn.
const SPANS: [i64; 2] = [8192, 32768];
const PIXELS: usize = 1024;
/// How far above sea level the spot may be, so it stands by the sea and not by a mountain lake.
const NEAR_SEA: i32 = 4;

/// One line naming the spot, its ground height, the nearest sea and the camera yaw facing it.
pub fn find(plan: &WorldPlan, spawn: (i64, i64), biome: &str) -> Result<String, String> {
    let wanted = plan
        .biomes()
        .iter()
        .position(|kind| kind.name.eq_ignore_ascii_case(biome))
        .ok_or_else(|| format!("no biome called '{biome}'"))?;
    let sea = plan.sea_level();
    let is_spot = |column: &Column| column.biome == wanted && column.fluid.is_none() && column.top <= sea + NEAR_SEA;
    let is_dry = |column: &Column| column.biome == wanted && column.fluid.is_none();
    let mut samples = Vec::new();
    let mut shore = None;
    for span in SPANS {
        let sample = Sample::take(plan, View { key: "find".into(), title: String::new(), center: spawn, span, pixels: PIXELS, relief: 1.0 });
        shore = nearest(&sample, spawn, is_spot);
        samples.push(sample);
        if shore.is_some() { break; }
    }
    let sample = samples.last().expect("at least one span");
    let Some(first) = shore else {
        let spot = samples.iter().find_map(|sample| nearest(sample, spawn, is_dry)).ok_or_else(|| format!("no dry {biome} within {} blocks of spawn", SPANS[1] / 2))?;
        return Ok(format!("{biome} at {}, {}: ground {} (sea level {}); no shore nearby", spot.0, spot.1, plan.column(spot.0, spot.1).top, sea));
    };
    let water = nearest(sample, first, |column| column.fluid.is_some_and(|fluid| plan.is_water(&fluid) && fluid.top <= sea)).ok_or("no sea near it")?;
    // Stand on the stretch of shore closest to that sea.
    let spot = nearest(sample, water, is_spot).unwrap_or(first);
    let (dx, dz) = ((water.0 - spot.0) as f64, (water.1 - spot.1) as f64);
    // Unreal's yaw 0 looks east (+x) and 90 looks south (+z).
    let yaw = dz.atan2(dx).to_degrees();
    Ok(format!(
        "{biome} at {}, {}: ground {} (sea level {}); nearest sea at {}, {}, {:.0} blocks away, camera yaw {yaw:.0}",
        spot.0,
        spot.1,
        plan.column(spot.0, spot.1).top,
        sea,
        water.0,
        water.1,
        dx.hypot(dz)
    ))
}

/// The sampled block nearest to `from` whose column matches.
fn nearest(sample: &Sample, from: (i64, i64), matches: impl Fn(&Column) -> bool) -> Option<(i64, i64)> {
    let pixels = sample.view.pixels;
    (0..pixels * pixels)
        .filter(|&index| matches(&sample.columns[index]))
        .map(|index| sample.view.block_at(index % pixels, index / pixels))
        .min_by_key(|&(x, z)| (x - from.0).pow(2) + (z - from.1).pow(2))
}
