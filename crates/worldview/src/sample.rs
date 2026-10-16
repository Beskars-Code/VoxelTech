//! A view of the world (an area and a resolution) and the columns sampled for it.

use rayon::prelude::*;
use worldgen::generate::{Column, WorldPlan};

/// A square area of the world drawn at a fixed number of pixels per side.
/// The map's right is east (+x) and its bottom is south (+z).
pub struct View {
    pub key: String,
    pub title: String,
    pub center: (i64, i64),
    /// Blocks along each side.
    pub span: i64,
    /// Pixels along each side.
    pub pixels: usize,
    /// How much hills are exaggerated in the shading, so wide views still show relief.
    pub relief: f64,
}

impl View {
    pub fn blocks_per_pixel(&self) -> f64 {
        self.span as f64 / self.pixels as f64
    }

    /// The block at the center of a pixel.
    pub fn block_at(&self, px: usize, py: usize) -> (i64, i64) {
        let step = self.blocks_per_pixel();
        let corner = |center: i64| center as f64 - self.span as f64 / 2.0;
        let along = |corner: f64, pixel: usize| (corner + (pixel as f64 + 0.5) * step).floor() as i64;
        (along(corner(self.center.0), px), along(corner(self.center.1), py))
    }
}

/// Every pixel's column, row by row.
pub struct Sample {
    pub view: View,
    pub columns: Vec<Column>,
}

impl Sample {
    /// Samples every pixel on all cores.
    pub fn take(plan: &WorldPlan, view: View) -> Self {
        let pixels = view.pixels;
        let columns = (0..pixels * pixels)
            .into_par_iter()
            .map(|index| {
                let (x, z) = view.block_at(index % pixels, index / pixels);
                plan.column(x, z)
            })
            .collect();
        Self { view, columns }
    }

    /// The block coordinates of the highest ground in the view.
    pub fn highest_block(&self) -> (i64, i64) {
        let (index, _) = self.columns.iter().enumerate().max_by_key(|(_, column)| column.top).expect("a view has pixels");
        self.view.block_at(index % self.view.pixels, index / self.view.pixels)
    }

    pub fn column(&self, px: usize, py: usize) -> &Column {
        &self.columns[py * self.view.pixels + px]
    }

    /// The column at a pixel, clamped to the image, for looking at neighbors.
    pub fn column_clamped(&self, px: isize, py: isize) -> &Column {
        let last = self.view.pixels as isize - 1;
        self.column(px.clamp(0, last) as usize, py.clamp(0, last) as usize)
    }
}
