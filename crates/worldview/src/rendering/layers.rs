//! The map layers. Each layer is one entry in `LAYERS` and one drawing
//! function, so a new feature (rivers, structures) adds one entry.

use rayon::prelude::*;
use worldgen::generate::{AIR, Column, WorldPlan};

use super::colors::BlockColors;
use super::image::{Image, Rgba, mix, opaque, ramp, shade};
use crate::sample::Sample;

/// Everything a layer can draw from.
pub struct Context<'a> {
    pub plan: &'a WorldPlan,
    pub sample: &'a Sample,
    pub colors: &'a BlockColors,
}

#[derive(Clone, Copy, PartialEq)]
pub enum Kind {
    /// A full picture; one base is shown at a time.
    Base,
    /// Drawn over the base, mostly transparent.
    Overlay,
}

pub struct Layer {
    pub key: &'static str,
    pub title: &'static str,
    pub kind: Kind,
    /// Most blocks per pixel the layer is worth drawing at (detail layers skip wide views).
    pub max_blocks_per_pixel: f64,
    pub draw: fn(&Context) -> Image,
}

pub const LAYERS: &[Layer] = &[
    Layer { key: "terrain", title: "Terrain (height)", kind: Kind::Base, max_blocks_per_pixel: f64::MAX, draw: terrain },
    Layer { key: "surface", title: "Surface blocks", kind: Kind::Base, max_blocks_per_pixel: f64::MAX, draw: surface },
    Layer { key: "landscape", title: "Landscape (surface with trees and rocks)", kind: Kind::Base, max_blocks_per_pixel: 2.0, draw: landscape },
    Layer { key: "biomes", title: "Biomes", kind: Kind::Base, max_blocks_per_pixel: f64::MAX, draw: biomes },
    Layer { key: "temperature", title: "Temperature", kind: Kind::Base, max_blocks_per_pixel: f64::MAX, draw: temperature },
    Layer { key: "humidity", title: "Humidity", kind: Kind::Base, max_blocks_per_pixel: f64::MAX, draw: humidity },
    Layer { key: "continents", title: "Continentalness", kind: Kind::Base, max_blocks_per_pixel: f64::MAX, draw: continents },
    Layer { key: "drainage", title: "Drainage (where water flows)", kind: Kind::Base, max_blocks_per_pixel: f64::MAX, draw: drainage },
    Layer { key: "caves_deep", title: "Caves, deep (1/4 of sea level)", kind: Kind::Overlay, max_blocks_per_pixel: 16.0, draw: caves_deep },
    Layer { key: "caves_mid", title: "Caves, middle (1/2 of sea level)", kind: Kind::Overlay, max_blocks_per_pixel: 16.0, draw: caves_mid },
    Layer { key: "caves_high", title: "Caves, shallow (just under sea level)", kind: Kind::Overlay, max_blocks_per_pixel: 16.0, draw: caves_high },
    Layer { key: "openings", title: "Cave mouths and ravines", kind: Kind::Overlay, max_blocks_per_pixel: 16.0, draw: openings },
    Layer { key: "ores", title: "Ore veins (top ore)", kind: Kind::Overlay, max_blocks_per_pixel: 16.0, draw: ores },
    Layer { key: "landforms", title: "Landforms (mesas, spires, canyons, volcanoes, dunes, sea cliffs, fjords, atolls, sinkholes)", kind: Kind::Overlay, max_blocks_per_pixel: f64::MAX, draw: landforms },
    Layer { key: "features", title: "Trees, rocks and vein outcrops", kind: Kind::Overlay, max_blocks_per_pixel: 2.0, draw: features },
];

const WATER_SHALLOW: [u8; 3] = [64, 132, 196];
const WATER_DEEP: [u8; 3] = [12, 40, 86];
const LAND: [[u8; 3]; 6] = [[96, 156, 84], [150, 176, 98], [196, 182, 120], [150, 128, 100], [124, 118, 112], [244, 246, 250]];
const CLEAR: Rgba = [0, 0, 0, 0];
/// Water this many blocks deep or more draws in the darkest blue.
const WATER_DARKEST_DEPTH: f64 = 100.0;

/// Draws every pixel on all cores.
fn draw(context: &Context, pixel: impl Fn(usize, usize, &Column) -> Rgba + Sync) -> Image {
    let size = context.sample.view.pixels;
    let pixels = (0..size * size)
        .into_par_iter()
        .map(|index| {
            let (px, py) = (index % size, index / size);
            pixel(px, py, context.sample.column(px, py))
        })
        .collect();
    Image::from_pixels(size, size, pixels)
}

/// Light from the north-west: brighter on slopes facing it, darker away.
fn hillshade(context: &Context, px: usize, py: usize) -> f64 {
    let sample = context.sample;
    shade_from(context, |dx, dy| f64::from(sample.column_clamped(px as isize + dx, py as isize + dy).top))
}

/// Hillshade from any height map: `height(dx, dy)` is the height that many pixels away.
fn shade_from(context: &Context, height: impl Fn(isize, isize) -> f64) -> f64 {
    let sample = context.sample;
    let scale = sample.view.relief / (2.0 * sample.view.blocks_per_pixel());
    let (east, south) = ((height(1, 0) - height(-1, 0)) * scale, (height(0, 1) - height(0, -1)) * scale);
    let normal = [-east, 1.0, -south];
    let length = (normal[0] * normal[0] + 1.0 + normal[2] * normal[2]).sqrt();
    let light = [-0.5, 0.7, -0.5];
    let facing = (normal[0] * light[0] + normal[1] * light[1] + normal[2] * light[2]) / (length * 0.866);
    0.45 + 0.65 * facing.clamp(0.0, 1.2)
}

/// Water is blue by depth; other fluids use their actual surface material.
fn fluid_color(context: &Context, column: &Column) -> Option<[u8; 3]> {
    let fluid = column.fluid?;
    if context.plan.is_water(&fluid) {
        return Some(mix(WATER_SHALLOW, WATER_DEEP, f64::from(fluid.top - column.top) / WATER_DARKEST_DEPTH));
    }
    context.colors.top(fluid.surface)
}

fn covered_color(context: &Context, column: &Column, ground: [u8; 3]) -> [u8; 3] {
    let Some(color) = fluid_color(context, column) else { return ground };
    if column.fluid.is_some_and(|fluid| context.plan.is_water(&fluid)) { mix(ground, color, 0.7) } else { color }
}

fn terrain(context: &Context) -> Image {
    let peak = f64::from(context.plan.height() - context.plan.sea_level() - 40);
    draw(context, |px, py, column| {
        let land = ramp(&LAND, f64::from(column.top - context.plan.sea_level()) / peak);
        let color = fluid_color(context, column).unwrap_or(land);
        opaque(shade(color, hillshade(context, px, py)))
    })
}

fn surface(context: &Context) -> Image {
    draw(context, |px, py, column| {
        let (x, z) = context.sample.view.block_at(px, py);
        let top = context.plan.block_at(column, x, column.top, z);
        let ground = context.colors.top(top).unwrap_or([0, 0, 0]);
        let color = covered_color(context, column, ground);
        opaque(shade(color, hillshade(context, px, py)))
    })
}

/// The surface seen from above with every feature block drawn on it: the
/// highest block in each pixel wins, then the whole picture is hillshaded.
fn landscape(context: &Context) -> Image {
    let view = &context.sample.view;
    let size = view.pixels;
    let mut heights = Vec::with_capacity(size * size);
    let mut colors = Vec::with_capacity(size * size);
    for index in 0..size * size {
        let (px, py) = (index % size, index / size);
        let column = context.sample.column(px, py);
        let (x, z) = view.block_at(px, py);
        // A cave mouth or ravine opens the top; show the first solid block below it.
        let floor = (0..=column.top).rev().find(|&y| context.plan.block_at(column, x, y, z) != AIR).unwrap_or(0);
        let ground = context.colors.top(context.plan.block_at(column, x, floor, z)).unwrap_or([0, 0, 0]);
        let ground = covered_color(context, column, ground);
        let height = f64::from(column.fluid.map_or(floor, |fluid| fluid.top).max(floor));
        // Ground cover (grass, flowers, bamboo) shows as its top block.
        let plant = context.plan.ground_cover(column, x, z).and_then(|(base, stack)| {
            let top = *stack.blocks.last()?;
            Some((f64::from(base) + stack.blocks.len() as f64 - 1.0, context.colors.top(top)?))
        });
        let (height, color) = plant.unwrap_or((height, ground));
        heights.push(height);
        colors.push(color);
    }
    let (x0, z0) = view.block_at(0, 0);
    for feature in context.plan.features_near(x0, z0, view.span) {
        feature.blocks(|x, y, z, block, _, _| {
            let (px, py) = (((x - x0) as f64 / view.blocks_per_pixel()) as isize, ((z - z0) as f64 / view.blocks_per_pixel()) as isize);
            // A pool's cleared air is no block to see.
            if block == AIR || !(0..size as isize).contains(&px) || !(0..size as isize).contains(&py) {
                return;
            }
            let index = py as usize * size + px as usize;
            if f64::from(y) >= heights[index] {
                heights[index] = f64::from(y);
                colors[index] = context.colors.top(block).unwrap_or(colors[index]);
            }
        });
    }
    let height_at = |px: isize, py: isize| heights[py.clamp(0, size as isize - 1) as usize * size + px.clamp(0, size as isize - 1) as usize];
    let pixels = (0..size * size)
        .map(|index| {
            let (px, py) = ((index % size) as isize, (index / size) as isize);
            opaque(shade(colors[index], shade_from(context, |dx, dy| height_at(px + dx, py + dy))))
        })
        .collect();
    Image::from_pixels(size, size, pixels)
}

fn biomes(context: &Context) -> Image {
    let kinds = context.plan.biomes();
    draw(context, |px, py, column| opaque(shade(kinds[column.biome].map_color, hillshade(context, px, py))))
}

/// Where each landform shapes the ground, in its map color.
fn landforms(context: &Context) -> Image {
    let colors: Vec<_> = context.plan.landforms().into_iter().map(|(_, color)| color).collect();
    draw(context, |px, py, column| column.landform.map_or(CLEAR, |index| opaque(shade(colors[index], hillshade(context, px, py)))))
}

fn temperature(context: &Context) -> Image {
    let stops = [[40, 70, 200], [90, 180, 220], [240, 230, 140], [230, 120, 50], [180, 30, 30]];
    draw(context, |_, _, column| opaque(ramp(&stops, column.climate.temperature)))
}

fn humidity(context: &Context) -> Image {
    let stops = [[200, 170, 110], [170, 200, 120], [60, 150, 90], [30, 90, 140]];
    draw(context, |_, _, column| opaque(ramp(&stops, column.climate.humidity)))
}

fn continents(context: &Context) -> Image {
    let stops = [[10, 30, 90], [50, 110, 190], [235, 235, 210], [110, 160, 80], [70, 100, 50]];
    draw(context, |_, _, column| opaque(ramp(&stops, 0.5 + 0.5 * column.continentalness)))
}

fn caves_deep(context: &Context) -> Image {
    caves_at(context, context.plan.sea_level() / 4)
}

fn caves_mid(context: &Context) -> Image {
    caves_at(context, context.plan.sea_level() / 2)
}

fn caves_high(context: &Context) -> Image {
    caves_at(context, context.plan.sea_level() - 20)
}

/// How much water drains through each place, on a log scale: rivers show as bright branching lines.
fn drainage(context: &Context) -> Image {
    let stops = [[20, 24, 32], [40, 70, 110], [70, 140, 210], [190, 230, 255]];
    draw(context, |px, py, column| {
        if column.fluid.is_some_and(|fluid| context.plan.is_water(&fluid)) && column.top < context.plan.sea_level() {
            return opaque([10, 20, 45]);
        }
        let (x, z) = context.sample.view.block_at(px, py);
        // A 256-block cell drains as much land as 16 of the 64-block cells this ramp was tuned on.
        opaque(ramp(&stops, (context.plan.flow_at(x, z).ln() + 0.77) / 7.0))
    })
}

/// A horizontal slice: open caves bright, solid ground clear, above the ground grey.
fn caves_at(context: &Context, y: i32) -> Image {
    draw(context, |px, py, column| {
        let (x, z) = context.sample.view.block_at(px, py);
        if y > column.top {
            return [40, 40, 40, 150];
        }
        match context.plan.block_at(column, x, y, z) {
            AIR => [80, 255, 230, 255],
            _ => CLEAR,
        }
    })
}

fn ores(context: &Context) -> Image {
    draw(context, |px, py, column| {
        let (x, z) = context.sample.view.block_at(px, py);
        let ore = context.plan.ore_in_column(column, x, z);
        ore.and_then(|block| context.colors.top(block)).map_or(CLEAR, opaque)
    })
}

/// Where the ground's top block is open: a cave mouth or a ravine.
fn openings(context: &Context) -> Image {
    draw(context, |px, py, column| {
        let (x, z) = context.sample.view.block_at(px, py);
        match context.plan.block_at(column, x, column.top, z) {
            AIR => [255, 60, 200, 255],
            _ => CLEAR,
        }
    })
}

/// A dot for every feature, in its marker block's color (leaves for a tree, ore for an outcrop).
fn features(context: &Context) -> Image {
    let view = &context.sample.view;
    let size = view.pixels;
    let mut image = Image::from_pixels(size, size, vec![CLEAR; size * size]);
    let (x0, z0) = view.block_at(0, 0);
    for feature in context.plan.features_near(x0, z0, view.span) {
        let px = ((feature.x - x0) as f64 / view.blocks_per_pixel()) as isize;
        let py = ((feature.z - z0) as f64 / view.blocks_per_pixel()) as isize;
        let color = context.colors.top(feature.marker()).unwrap_or([30, 90, 30]);
        for (dx, dy) in [(0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)] {
            let (x, y) = (px + dx, py + dy);
            if (0..size as isize).contains(&x) && (0..size as isize).contains(&y) {
                image.pixels[y as usize * size + x as usize] = opaque(shade(color, 0.8));
            }
        }
    }
    image
}
