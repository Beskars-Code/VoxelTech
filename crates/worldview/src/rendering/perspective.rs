//! A view across the land from a low camera, for judging how the ground looks
//! from where a player stands without running the game: from the middle of the
//! view's south edge, 30 blocks above the ground, looking north at 1:1 height.
//! Ground and water only (no trees), lit from the north-west, hazier far away.

use worldgen::generate::{AIR, WorldPlan};

use super::colors::BlockColors;
use super::image::{Image, Rgba, mix, opaque, shade};
use crate::sample::Sample;

const WIDTH: usize = 1280;
const HEIGHT: usize = 720;
/// Horizontal field of view, in degrees.
const FIELD_OF_VIEW: f64 = 80.0;
/// How far above the ground under it the camera floats, and how far it looks down, in degrees.
const CAMERA_RISE: f64 = 30.0;
const LOOK_DOWN: f64 = 6.0;
const SKY_TOP: [u8; 3] = [118, 166, 222];
const SKY_HORIZON: [u8; 3] = [206, 224, 240];
const WATER: [u8; 3] = [52, 112, 180];

/// The heights and lit colors of every pixel's column.
struct Ground {
    size: usize,
    heights: Vec<f64>,
    colors: Vec<[u8; 3]>,
}

pub fn perspective(plan: &WorldPlan, sample: &Sample, colors: &BlockColors) -> Image {
    let ground = Ground::new(plan, sample, colors);
    let size = ground.size as f64;
    let (camera_x, camera_z) = (size / 2.0, size - 1.0);
    let camera_y = ground.height_at(camera_x, camera_z) + CAMERA_RISE;
    let focal = (WIDTH as f64 / 2.0) / (FIELD_OF_VIEW.to_radians() / 2.0).tan();
    let horizon = HEIGHT as f64 / 2.0 + focal * LOOK_DOWN.to_radians().tan();
    let mut pixels: Vec<Rgba> = (0..WIDTH * HEIGHT)
        .map(|index| {
            let t = ((index / WIDTH) as f64 / horizon).clamp(0.0, 1.0);
            opaque(mix(SKY_TOP, SKY_HORIZON, t))
        })
        .collect();
    for screen_x in 0..WIDTH {
        // Looking north (toward -z): the ray goes up the map, spreading east and west.
        let across = (screen_x as f64 - WIDTH as f64 / 2.0) / focal;
        let mut lowest_drawn = HEIGHT;
        let mut distance = 1.0;
        while distance < size * 1.2 {
            let (x, z) = (camera_x + across * distance, camera_z - distance);
            let Some(index) = ground.index(x, z) else { break };
            let screen_y = horizon - (ground.heights[index] - camera_y) / distance * focal;
            let top = screen_y.max(0.0) as usize;
            if top < lowest_drawn {
                let haze = (distance / (size * 1.1)).clamp(0.0, 1.0).powf(1.5) * 0.75;
                let color = opaque(mix(ground.colors[index], SKY_HORIZON, haze));
                for screen_y in top..lowest_drawn {
                    pixels[screen_y * WIDTH + screen_x] = color;
                }
                lowest_drawn = top;
            }
            distance += 0.25 + distance / 400.0;
        }
    }
    Image::from_pixels(WIDTH, HEIGHT, pixels)
}

impl Ground {
    fn new(plan: &WorldPlan, sample: &Sample, colors: &BlockColors) -> Self {
        let size = sample.view.pixels;
        let step = sample.view.blocks_per_pixel();
        let mut heights = Vec::with_capacity(size * size);
        let mut tops = Vec::with_capacity(size * size);
        for index in 0..size * size {
            let (px, py) = (index % size, index / size);
            let column = sample.column(px, py);
            let (x, z) = sample.view.block_at(px, py);
            let floor = (0..=column.top).rev().find(|&y| plan.block_at(column, x, y, z) != AIR).unwrap_or(0);
            let color = colors.top(plan.block_at(column, x, floor, z)).unwrap_or([0, 0, 0]);
            let fluid = column.fluid.filter(|fluid| fluid.top >= floor);
            heights.push(f64::from(fluid.map_or(floor, |fluid| fluid.top)) / step);
            let color = match fluid {
                Some(fluid) if plan.is_water(&fluid) => mix(color, WATER, 0.8),
                Some(fluid) => colors.top(fluid.surface).unwrap_or(color),
                None => color,
            };
            tops.push(color);
        }
        let at = |px: isize, py: isize| heights[(py.clamp(0, size as isize - 1) as usize) * size + px.clamp(0, size as isize - 1) as usize];
        let colors = (0..size * size)
            .map(|index| {
                let (px, py) = ((index % size) as isize, (index / size) as isize);
                let (east, south) = (at(px + 1, py) - at(px - 1, py), at(px, py + 1) - at(px, py - 1));
                let normal = [-east / 2.0, 1.0, -south / 2.0];
                let length = (normal[0] * normal[0] + 1.0 + normal[2] * normal[2]).sqrt();
                let light = (-0.5 * normal[0] + 0.7 * normal[1] - 0.5 * normal[2]) / (length * 0.866);
                shade(tops[index], 0.4 + 0.7 * light.clamp(0.0, 1.2))
            })
            .collect();
        Self { size, heights, colors }
    }

    fn index(&self, x: f64, z: f64) -> Option<usize> {
        let (px, pz) = (x.floor(), z.floor());
        let inside = |v: f64| v >= 0.0 && v < self.size as f64;
        (inside(px) && inside(pz)).then(|| pz as usize * self.size + px as usize)
    }

    fn height_at(&self, x: f64, z: f64) -> f64 {
        self.index(x, z).map_or(0.0, |index| self.heights[index])
    }
}
