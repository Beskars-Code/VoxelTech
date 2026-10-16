use std::collections::HashMap;

use content::{Content, SECTION_BLOCKS};
use mesher::Mesher;
use worldgen::generate::{AIR, Column, Palette, WorldPlan};

pub const CELLS: i32 = 15;
pub const GRID: i32 = CELLS + 2;
/// Trees and rocks stand as occupied boxes up to this sample spacing.
/// Beyond it, tree crowns form a separate aggregate layer above true terrain.
pub const BOXED_FEATURES: i64 = 16;
pub const SECTION: usize = SECTION_BLOCKS as usize;

#[derive(Clone, Copy, PartialEq)]
pub struct Layer {
    pub bottom: f32,
    pub top: f32,
    pub color: [u8; 3],
    pub side: [u8; 3],
}

#[derive(Clone, Copy)]
pub struct Sample {
    pub ground: Layer,
    pub water: Option<Layer>,
    pub canopy: Option<Layer>,
}

/// One edited section's vertical line of blocks at block column `(x, z)`, bottom to top.
#[derive(Clone, Copy)]
pub struct Strip {
    pub x: i64,
    pub z: i64,
    pub level: i32,
    pub blocks: [u16; SECTION],
}

/// The edited sections' strips at a tile's samples, by block column.
pub struct Overrides {
    strips: HashMap<(i64, i64), Vec<Strip>>,
}

pub struct Horizon {
    pub plan: WorldPlan,
    colors: Vec<Option<[u8; 3]>>,
    side_colors: Vec<Option<[u8; 3]>>,
    liquids: Vec<bool>,
    plants: Vec<bool>,
    pub half_size: i32,
    pub height: i32,
}

impl Horizon {
    pub fn new(content: &Content, entries: Vec<(u16, String)>, seed: u64, mesher: &Mesher) -> Result<Self, String> {
        let world = content.home_world_type();
        let palette = Palette::new(entries.iter().map(|(number, id)| (id.clone(), *number)));
        let count = entries.iter().map(|(number, _)| usize::from(*number) + 1).max().unwrap_or(1);
        let colors = (0..count).map(|number| mesher.top_color(number as u16)).collect();
        let side_colors = (0..count).map(|number| mesher.side_color(number as u16)).collect();
        let liquids = (0..count).map(|number| mesher.is_liquid(number as u16)).collect();
        let plants = (0..count).map(|number| mesher.plant_mesh(number as u16).is_some()).collect();
        let plan = WorldPlan::new(content, world, seed, &palette)?;
        Ok(Self {
            plan,
            colors,
            side_colors,
            liquids,
            plants,
            half_size: (world.size / 2) as i32,
            height: world.height as i32,
        })
    }

    pub fn color(&self, number: u16) -> [u8; 3] {
        self.colors.get(usize::from(number)).copied().flatten().unwrap_or([105, 105, 105])
    }

    pub fn side_color(&self, number: u16) -> [u8; 3] {
        self.side_colors.get(usize::from(number)).copied().flatten().unwrap_or([105, 105, 105])
    }

    fn liquid(&self, number: u16) -> bool {
        self.liquids.get(usize::from(number)).copied().unwrap_or(false)
    }

    /// Whether a palette entry is drawn as its own voxel model (grass, flowers, lily pads, torches).
    fn plant(&self, number: u16) -> bool {
        self.plants.get(usize::from(number)).copied().unwrap_or(false)
    }

    fn layer(&self, bottom: f32, top: f32, block: u16) -> Layer {
        Layer { bottom, top, color: self.color(block), side: self.side_color(block) }
    }

    pub fn sample(&self, x: i64, z: i64, overrides: &Overrides) -> Sample {
        let column = self.plan.column(x, z);
        if let Some(strips) = overrides.strips.get(&(x, z)) {
            return self.edited_sample(&column, x, z, strips);
        }
        let top = (0..=column.top).rev().find(|&y| self.plan.block_at(&column, x, y, z) != AIR).unwrap_or(0);
        let water = column.water.map(|y| (y, self.plan.block_at(&column, x, y, z)));
        self.layered((top, self.plan.block_at(&column, x, top, z)), water)
    }

    /// The generated column with the edited sections' blocks laid over it, read from the top down:
    /// a liquid on top, or a block lying on liquid (ice), covers the first solid block below it.
    /// Plants stand on the ground; they are not its surface, so they read as air, as in the
    /// generated column, which leaves ground cover out.
    fn edited_sample(&self, column: &Column, x: i64, z: i64, strips: &[Strip]) -> Sample {
        let block = |y: i32| match strip_block(strips, y) {
            Some(number) if self.plant(number) => AIR,
            Some(number) => number,
            None => self.plan.block_at(column, x, y, z),
        };
        let highest = strips.iter().map(|strip| (strip.level + 1) * SECTION as i32 - 1).max().unwrap_or(0);
        let start = highest.max(column.water.unwrap_or(column.top));
        let Some(top) = (0..=start).rev().find(|&y| block(y) != AIR) else { return self.layered((-1, AIR), None) };
        let first = block(top);
        let wet = self.liquid(first) || self.liquid(block((top - 1).max(0)));
        if !wet { return self.layered((top, first), None); }
        let solid = (0..top).rev().find(|&y| { let number = block(y); number != AIR && !self.liquid(number) });
        self.layered(solid.map_or((-1, AIR), |y| (y, block(y))), Some((top, first)))
    }

    /// A sample from its ground's top block and its water's top block: a liquid one is a water
    /// layer over the ground, a solid one (ice) stands in for the ground from the ground's top up.
    fn layered(&self, (top, block): (i32, u16), water: Option<(i32, u16)>) -> Sample {
        let ground = self.layer(0.0, (top + 1) as f32, block);
        let Some((y, block)) = water else { return Sample { ground, water: None, canopy: None } };
        let layer = self.layer(ground.top, (y + 1) as f32, block);
        if !self.liquid(block) { return Sample { ground: layer, water: None, canopy: None }; }
        Sample { ground, water: Some(layer), canopy: None }
    }

    fn canopy(&self, sample: Sample, x: i64, z: i64, overrides: &Overrides) -> Option<Layer> {
        if overrides.contains(x, z) { return None; }
        if sample.water.is_some() || sample.ground.bottom > 0.0 { return None; }
        let crown = self.plan.representative_canopy(x, z)?;
        let bottom = (crown.bottom as f32).max(sample.ground.top).max(0.0);
        let top = (crown.top as f32).min(self.height as f32);
        if bottom >= top { return None; }
        Some(self.layer(bottom, top, crown.leaves))
    }

    /// The tile's samples with their one-cell border ring. Only the tile's own cells get crowns.
    pub fn samples(&self, x0: i64, z0: i64, stride: i64, overrides: &Overrides) -> Vec<Sample> {
        let crowns = stride > BOXED_FEATURES;
        let mut samples = Vec::with_capacity((GRID * GRID) as usize);
        for z in -1..=CELLS {
            for x in -1..=CELLS {
                let (wx, wz) = (self.clamp(x0 + i64::from(x) * stride), self.clamp(z0 + i64::from(z) * stride));
                let mut sample = self.sample(wx, wz, overrides);
                if crowns && inside(x, z) { sample.canopy = self.canopy(sample, wx, wz, overrides); }
                samples.push(sample);
            }
        }
        samples
    }

    pub fn clamp(&self, value: i64) -> i64 {
        value.clamp(-i64::from(self.half_size), i64::from(self.half_size) - 1)
    }
}

fn inside(x: i32, z: i32) -> bool {
    (0..CELLS).contains(&x) && (0..CELLS).contains(&z)
}

fn strip_block(strips: &[Strip], y: i32) -> Option<u16> {
    let level = y.div_euclid(SECTION as i32);
    let strip = strips.iter().find(|strip| strip.level == level)?;
    Some(strip.blocks[y.rem_euclid(SECTION as i32) as usize])
}

impl Overrides {
    pub fn new(strips: &[Strip]) -> Self {
        let mut columns: HashMap<(i64, i64), Vec<Strip>> = HashMap::new();
        for strip in strips { columns.entry((strip.x, strip.z)).or_default().push(*strip); }
        Self { strips: columns }
    }

    pub fn contains(&self, x: i64, z: i64) -> bool {
        self.strips.contains_key(&(x, z))
    }
}
