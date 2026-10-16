use std::collections::HashMap;

use content::{Content, Crown, Shape};
use mesher::Mesher;
use worldgen::generate::{Palette, WorldPlan};

pub const CELLS: i32 = 15;
pub const GRID: i32 = CELLS + 2;
/// Trees and rocks stand as boxes up to this sample spacing. Past it, a sample under
/// a tree's grid cell becomes the tree's canopy, as a far forest reads.
pub const BOXED_FEATURES: i64 = 16;

#[derive(Clone, Copy)]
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
}

#[derive(Clone, Copy)]
pub struct Column {
    pub x: i64,
    pub z: i64,
    pub solid_height: i32,
    pub liquid_height: i32,
    pub solid: u16,
    pub liquid: u16,
}

pub struct Overrides {
    columns: HashMap<(i64, i64), Column>,
}

pub struct Horizon {
    pub plan: WorldPlan,
    colors: Vec<Option<[u8; 3]>>,
    side_colors: Vec<Option<[u8; 3]>>,
    liquids: Vec<bool>,
    forest: Vec<bool>,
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
        let mut forest = vec![false; count];
        for feature in content.features() {
            let Shape::Tree(tree) = &feature.shape else { continue };
            if tree.crown == Crown::None { continue; }
            forest[usize::from(palette.number(&tree.leaves)?)] = true;
        }
        let plan = WorldPlan::new(content, world, seed, &palette)?;
        Ok(Self {
            plan,
            colors,
            side_colors,
            liquids,
            forest,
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

    fn layer(&self, bottom: f32, top: f32, block: u16) -> Layer {
        Layer { bottom, top, color: self.color(block), side: self.side_color(block) }
    }

    pub fn sample(&self, x: i64, z: i64, overrides: &Overrides) -> Sample {
        if let Some(column) = overrides.columns.get(&(x, z)) {
            return self.server_sample(column);
        }
        let column = self.plan.column(x, z);
        let top = (0..=column.top).rev().find(|&y| self.plan.block_at(&column, x, y, z) != 0).unwrap_or(0);
        let ground = self.layer(0.0, (top + 1) as f32, self.plan.block_at(&column, x, top, z));
        let water = column.water.map(|y| {
            let block = self.plan.block_at(&column, x, y, z);
            (self.layer(ground.top, (y + 1) as f32, block), self.liquid(block))
        });
        match water {
            Some((ice, false)) => Sample { ground: ice, water: None },
            _ => Sample { ground, water: water.map(|(layer, _)| layer) },
        }
    }

    fn server_sample(&self, column: &Column) -> Sample {
        let ground = self.layer(0.0, column.solid_height as f32, column.solid);
        let water = (column.liquid != 0).then(|| self.layer(ground.top, column.liquid_height as f32, column.liquid));
        Sample { ground, water }
    }

    /// Raises a sample under a tree's grid cell to the crown's top, in the leaves' colors.
    fn canopy(&self, sample: &mut Sample, x: i64, z: i64) {
        let Some((top, marker)) = self.plan.representative_feature(x, z) else { return };
        if !self.forest.get(usize::from(marker)).copied().unwrap_or(false) { return; }
        if (top as f32) < sample.ground.top { return; }
        sample.ground = self.layer(sample.ground.bottom, (top + 1) as f32, marker);
    }

    pub fn samples(&self, x0: i64, z0: i64, stride: i64, overrides: &Overrides) -> Vec<Sample> {
        let mut samples = Vec::with_capacity((GRID * GRID) as usize);
        for z in -1..=CELLS {
            for x in -1..=CELLS {
                let (wx, wz) = (self.clamp(x0 + i64::from(x) * stride), self.clamp(z0 + i64::from(z) * stride));
                let mut sample = self.sample(wx, wz, overrides);
                if stride > BOXED_FEATURES && !overrides.contains(wx, wz) { self.canopy(&mut sample, wx, wz); }
                samples.push(sample);
            }
        }
        samples
    }

    pub fn clamp(&self, value: i64) -> i64 {
        value.clamp(-i64::from(self.half_size), i64::from(self.half_size) - 1)
    }
}

impl Overrides {
    pub fn new(columns: &[Column]) -> Self {
        Self { columns: columns.iter().map(|c| ((c.x, c.z), *c)).collect() }
    }

    pub fn contains(&self, x: i64, z: i64) -> bool {
        self.columns.contains_key(&(x, z))
    }
}
