//! GregTech-style ore veins: at most one vein per grid cell, and a vein never
//! leaves its cell, so a chunk only needs the vein of the cell it sits in.
//! Some veins show on the surface as big rocks with their ores in them.

use content::{Content, Outcrops, SECTION_BLOCKS, VeinPlacement};

use super::noise::fractal_2d;
use super::palette::Palette;
use super::random::{ORE, OUTCROP, VEIN, VEIN_EDGE, between, pick_weighted, roll};

struct VeinKind {
    id: String,
    heights: [u32; 2],
    thickness: i32,
    radius: f64,
    density: f64,
    primary: u16,
    secondary: u16,
    between: u16,
    sporadic: u16,
}

pub struct VeinPlan {
    cell_chunks: i32,
    chance: f64,
    kinds: Vec<VeinKind>,
    weights: Vec<u32>,
    outcrops: OutcropPlan,
}

struct OutcropPlan {
    chance: f64,
    count: [u32; 2],
    radius: [u32; 2],
    ore: f64,
}

/// A rock showing a vein, before it is set on the ground.
pub struct Outcrop {
    pub x: i64,
    pub z: i64,
    pub radius: f64,
    /// The vein's ores, the main one twice so it shows most.
    pub ores: Vec<u16>,
    /// Share of the rock's blocks that are ore.
    pub share: f64,
}

/// A vein placed in one cell.
pub struct PlacedVein<'a> {
    kind: &'a VeinKind,
    center_x: f64,
    center_z: f64,
    bottom: i32,
}

impl VeinPlan {
    pub fn new(placement: &VeinPlacement, content: &Content, palette: &Palette) -> Result<Self, String> {
        let mut kinds = Vec::new();
        let mut weights = Vec::new();
        for id in &placement.kinds {
            let vein = content.vein(id.as_str()).ok_or_else(|| format!("no vein '{id}'"))?;
            kinds.push(VeinKind {
                id: vein.id.as_str().to_string(),
                heights: vein.heights,
                thickness: vein.thickness as i32,
                radius: f64::from(vein.radius),
                density: f64::from(vein.density),
                primary: palette.number(&vein.primary)?,
                secondary: palette.number(&vein.secondary)?,
                between: palette.number(&vein.between)?,
                sporadic: palette.number(&vein.sporadic)?,
            });
            weights.push(vein.weight);
        }
        Ok(Self {
            cell_chunks: placement.spacing_chunks as i32,
            chance: f64::from(placement.chance),
            kinds,
            weights,
            outcrops: OutcropPlan::new(&placement.outcrops),
        })
    }

    /// The vein of the cell holding this chunk, if that cell has one.
    pub fn vein_for_chunk(&self, seed: u64, chunk_x: i32, chunk_z: i32) -> Option<PlacedVein<'_>> {
        self.vein_in_cell(seed, i64::from(chunk_x.div_euclid(self.cell_chunks)), i64::from(chunk_z.div_euclid(self.cell_chunks)))
    }

    /// Every outcrop rock that can reach the square from `(x0, z0)` that is `width` blocks wide.
    pub(super) fn try_outcrops_near(&self, seed: u64, x0: i64, z0: i64, width: i64, work: &super::QueryWork<'_>) -> Option<Vec<Outcrop>> {
        let cell_blocks = i64::from(self.cell_chunks) * i64::from(SECTION_BLOCKS);
        let reach = i64::from(self.outcrops.radius[1]) + 2;
        let cells = |from: i64| (from - reach).div_euclid(cell_blocks)..=(from + width - 1 + reach).div_euclid(cell_blocks);
        let mut rocks = Vec::new();
        for cell_z in cells(z0) {
            for cell_x in cells(x0) {
                work.step()?;
                if let Some(vein) = self.vein_in_cell(seed, cell_x, cell_z) {
                    for rock in self.outcrops.rocks(seed, (cell_x, cell_z), &vein, work)? { work.push(&mut rocks, rock)?; }
                }
            }
        }
        Some(rocks)
    }

    fn vein_in_cell(&self, seed: u64, cell_x: i64, cell_z: i64) -> Option<PlacedVein<'_>> {
        if self.kinds.is_empty() || roll(seed, VEIN, cell_x, cell_z, 0) >= self.chance {
            return None;
        }
        let kind = &self.kinds[pick_weighted(&self.weights, roll(seed, VEIN, cell_x, cell_z, 1))];
        let cell_blocks = f64::from(self.cell_chunks * SECTION_BLOCKS as i32);
        let free = cell_blocks - 2.0 * kind.radius;
        Some(PlacedVein {
            kind,
            center_x: cell_x as f64 * cell_blocks + kind.radius + roll(seed, VEIN, cell_x, cell_z, 2) * free,
            center_z: cell_z as f64 * cell_blocks + kind.radius + roll(seed, VEIN, cell_x, cell_z, 3) * free,
            bottom: between(roll(seed, VEIN, cell_x, cell_z, 4), kind.heights) as i32,
        })
    }
}

impl OutcropPlan {
    fn new(outcrops: &Outcrops) -> Self {
        Self { chance: f64::from(outcrops.chance), count: outcrops.count, radius: outcrops.radius, ore: f64::from(outcrops.ore) }
    }

    /// The rocks above one vein, inside the middle of its outline (so they stay in the vein's cell).
    fn rocks(&self, seed: u64, (cell_x, cell_z): (i64, i64), vein: &PlacedVein, work: &super::QueryWork<'_>) -> Option<Vec<Outcrop>> {
        let roll_at = |index: i64| roll(seed, OUTCROP, cell_x, cell_z, index);
        if roll_at(0) >= self.chance {
            return Some(Vec::new());
        }
        let kind = vein.kind;
        let ores = [kind.primary, kind.primary, kind.secondary, kind.between, kind.sporadic];
        let spread = (kind.radius - f64::from(self.radius[1])).max(0.0) * 0.6;
        let mut rocks = Vec::new();
        for rock in 0..i64::from(between(roll_at(1), self.count)) {
            work.step()?;
            let angle = roll_at(2 + rock * 3) * std::f64::consts::TAU;
            let out = spread * roll_at(3 + rock * 3).sqrt();
            let placed = Outcrop {
                x: (vein.center_x + out * angle.cos()).floor() as i64,
                z: (vein.center_z + out * angle.sin()).floor() as i64,
                radius: f64::from(between(roll_at(4 + rock * 3), self.radius)),
                ores: work.copied(&ores)?,
                share: self.ore,
            };
            work.push(&mut rocks, placed)?;
        }
        Some(rocks)
    }
}

impl PlacedVein<'_> {
    /// The vein's ID, such as `voxeltech:copper_vein`.
    pub fn id(&self) -> &str {
        &self.kind.id
    }

    /// The heights the vein spans.
    pub fn rows(&self) -> std::ops::Range<i32> {
        self.bottom..self.bottom + self.kind.thickness
    }

    /// The ore at a block inside the vein, or `None` where the vein leaves the stone alone.
    /// Bottom to top: secondary, between, primary, with sporadic ore anywhere.
    pub fn ore_at(&self, seed: u64, x: i64, y: i32, z: i64) -> Option<u16> {
        let layer = y - self.bottom;
        if layer < 0 || layer >= self.kind.thickness || !self.covers(seed, x, z) {
            return None;
        }
        let density_roll = roll(seed, ORE, x, i64::from(y), z);
        (density_roll < self.kind.density).then(|| self.ore_in_layer(layer, density_roll))
    }

    /// Whether the column is inside the vein's ragged outline.
    pub fn covers(&self, seed: u64, x: i64, z: i64) -> bool {
        let (dx, dz) = (x as f64 + 0.5 - self.center_x, z as f64 + 0.5 - self.center_z);
        let edge = self.kind.radius * (0.875 + 0.125 * fractal_2d(seed, VEIN_EDGE, x as f64 / 6.0, z as f64 / 6.0, 1));
        dx * dx + dz * dz <= edge * edge
    }

    /// One ore in eight is sporadic; the rest follow the layer, bottom to top.
    fn ore_in_layer(&self, layer: i32, density_roll: f64) -> u16 {
        if density_roll < self.kind.density / 8.0 {
            self.kind.sporadic
        } else if layer * 8 < self.kind.thickness * 3 {
            self.kind.secondary
        } else if layer * 8 < self.kind.thickness * 5 {
            self.kind.between
        } else {
            self.kind.primary
        }
    }
}
