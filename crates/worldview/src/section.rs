//! A vertical cut through the world along the view's middle row (west to
//! east), one pixel per block of height: ground, ores, caves, water and sky.

use rayon::prelude::*;
use worldgen::generate::{AIR, WorldPlan};

use crate::colors::BlockColors;
use crate::image::{Image, Rgba, opaque};
use crate::sample::Sample;

const SKY: Rgba = [176, 208, 236, 255];
const CAVE: Rgba = [24, 22, 28, 255];

pub fn cross_section(plan: &WorldPlan, sample: &Sample, colors: &BlockColors) -> Image {
    let width = sample.view.pixels;
    let height = plan.height() as usize;
    let row = width / 2;
    let columns: Vec<Vec<Rgba>> = (0..width)
        .into_par_iter()
        .map(|px| {
            let (x, z) = sample.view.block_at(px, row);
            let column = sample.column(px, row);
            (0..height as i32).map(|y| pixel(colors, plan.block_at(column, x, y, z), y <= column.top)).collect()
        })
        .collect();
    let mut pixels = vec![SKY; width * height];
    for (px, column) in columns.iter().enumerate() {
        for (y, color) in column.iter().enumerate() {
            pixels[(height - 1 - y) * width + px] = *color;
        }
    }
    Image::from_pixels(width, height, pixels)
}

fn pixel(colors: &BlockColors, block: u16, underground: bool) -> Rgba {
    match (block, underground) {
        (AIR, true) => CAVE,
        (AIR, false) => SKY,
        _ => colors.side(block).map_or(SKY, opaque),
    }
}
