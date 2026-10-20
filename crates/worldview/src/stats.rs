//! Numbers about a view, for tuning without guessing from colors: how much is
//! land, how high the land rises, and how much of it each biome covers.

use serde_json::{Value, json};
use worldgen::generate::WorldPlan;

use crate::sample::Sample;

/// Height percentiles reported for land, in blocks above sea level.
const PERCENTILES: [usize; 5] = [10, 50, 90, 99, 100];
/// Heights above sea level whose share of the land is reported: how much of it is mountains.
const HIGH: [i32; 3] = [150, 200, 250];
/// A slope this steep (height change per block) or steeper counts as steep ground.
const STEEP: f64 = 0.5;

pub fn view_stats(plan: &WorldPlan, sample: &Sample) -> Value {
    let sea_level = plan.sea_level();
    let mut land: Vec<i32> = sample.columns.iter().map(|column| column.top - sea_level).filter(|&height| height > 0).collect();
    land.sort_unstable();
    let total = sample.columns.len();
    let heights: Vec<Value> = PERCENTILES
        .iter()
        .map(|&percent| {
            let height = land.get((land.len().saturating_sub(1)) * percent / 100).copied().unwrap_or(0);
            json!({ "percent": percent, "height": height })
        })
        .collect();
    let high: Vec<Value> = HIGH
        .iter()
        .map(|&height| json!({ "height": height, "percent": share(land.len() - land.partition_point(|&h| h <= height), land.len()) }))
        .collect();
    let dry: Vec<_> = sample.columns.iter().filter(|column| column.top > sea_level && column.fluid.is_none()).collect();
    let steep = dry.iter().filter(|column| column.slope >= STEEP).count();
    let cliffs = dry.iter().filter(|column| column.cliff).count();
    let mut biome_counts = vec![0usize; plan.biomes().len()];
    for column in &sample.columns {
        biome_counts[column.biome] += 1;
    }
    let biomes: Vec<Value> = plan
        .biomes()
        .iter()
        .zip(biome_counts)
        .map(|(kind, count)| json!({ "name": kind.name, "percent": share(count, total) }))
        .collect();
    let has_water = |column: &&worldgen::generate::Column| column.fluid.is_some_and(|fluid| plan.is_water(&fluid));
    let sea = sample.columns.iter().filter(|column| has_water(column) && column.top < sea_level).count();
    let inland_water = sample.columns.iter().filter(|column| has_water(column) && column.top >= sea_level).count();
    let other_fluid = sample.columns.iter().filter(|column| column.fluid.is_some_and(|fluid| !plan.is_water(&fluid))).count();
    json!({
        "landPercent": share(land.len(), total),
        "seaPercent": share(sea, total),
        "inlandWaterPercent": share(inland_water, total),
        "otherFluidPercent": share(other_fluid, total),
        "landHeights": heights,
        "highLand": high,
        "steepPercent": share(steep, dry.len()),
        "cliffPercent": share(cliffs, dry.len()),
        "biomes": biomes,
    })
}

/// One line for the console.
pub fn summary(stats: &Value) -> String {
    let heights: Vec<String> = stats["landHeights"]
        .as_array()
        .into_iter()
        .flatten()
        .map(|entry| format!("p{}={}", entry["percent"], entry["height"]))
        .collect();
    let high: Vec<String> = stats["highLand"]
        .as_array()
        .into_iter()
        .flatten()
        .map(|entry| format!("over {} {}%", entry["height"], entry["percent"]))
        .collect();
    let biomes: Vec<String> = stats["biomes"]
        .as_array()
        .into_iter()
        .flatten()
        .filter(|entry| entry["percent"].as_f64().unwrap_or(0.0) > 0.0)
        .map(|entry| format!("{} {}%", entry["name"].as_str().unwrap_or("?"), entry["percent"]))
        .collect();
    format!(
        "land {}%, sea {}%, rivers and lakes {}%, other fluids {}%, land height above sea {} (land {}); dry land steep {}%, cliffs {}%; {}",
        stats["landPercent"],
        stats["seaPercent"],
        stats["inlandWaterPercent"],
        stats["otherFluidPercent"],
        heights.join(" "),
        high.join(", "),
        stats["steepPercent"],
        stats["cliffPercent"],
        biomes.join(", ")
    )
}

fn share(count: usize, total: usize) -> f64 {
    (count as f64 * 1000.0 / total.max(1) as f64).round() / 10.0
}
