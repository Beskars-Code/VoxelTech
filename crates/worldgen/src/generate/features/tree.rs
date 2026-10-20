//! Trees: a trunk 1 to 3 blocks wide, flared roots on giants, and a crown
//! (round, cone, blob, umbrella, drooping willow, palm fronds, or none).

use std::f64::consts::TAU;

use content::{BlockRotation, Content, Crown, Facing, TreeShape};

use super::{Drawing, FeatureKind, Part, Put, size};
use crate::generate::palette::Palette;
use crate::generate::QueryWork;
use crate::generate::random::{CROWN, SHAPE, roll};

/// Willow strands hang from the outer part of the crown (past this share of
/// its radius), from about this share of the columns there, and reach down up
/// to this share of the radius.
const STRANDS_FROM: f64 = 0.5;
const STRAND_SHARE: f64 = 0.55;
const STRAND_LENGTH: f64 = 0.9;

pub struct TreeKind {
    log: u16,
    rotation: BlockRotation,
    leaves: u16,
    trunk_height: [u32; 2],
    width: i32,
    crown: Crown,
    crown_radius: [u32; 2],
}

/// One tree with its size rolled. Heights are world y; `top` is the trunk's highest block.
struct Tree {
    log: u16,
    rotation: BlockRotation,
    leaves: u16,
    base: i32,
    top: i32,
    width: i32,
    crown: Crown,
    radius: i32,
}

impl TreeKind {
    pub fn new(shape: &TreeShape, palette: &Palette, content: &Content) -> Result<Self, String> {
        Ok(Self {
            log: palette.number(&shape.log)?,
            rotation: content.block_of(&shape.log).expect("feature block references are checked").rotation,
            leaves: palette.number(&shape.leaves)?,
            trunk_height: shape.trunk_height,
            width: shape.trunk_width as i32,
            crown: shape.crown,
            crown_radius: shape.crown_radius,
        })
    }
}

impl FeatureKind for TreeKind {
    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32, work: &QueryWork<'_>) -> Option<Box<dyn Drawing>> {
        let trunk = size(roll_at(0), self.trunk_height);
        Some(work.boxed(Tree {
            log: self.log,
            rotation: self.rotation,
            leaves: self.leaves,
            base,
            top: base + trunk - 1,
            width: self.width,
            crown: self.crown,
            radius: size(roll_at(1), self.crown_radius),
        })?)
    }
}

impl Drawing for Tree {
    fn top(&self) -> i32 {
        self.top + self.radius + 2
    }

    fn marker(&self) -> u16 {
        if self.crown == Crown::None { self.log } else { self.leaves }
    }

    fn blocks(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        match self.crown {
            Crown::Umbrella => self.umbrella(seed, x, z, work, put),
            Crown::Palm => self.palm(seed, x, z, work, put),
            _ => { self.crown(seed, x, z, work, put)?; self.trunk(x, z, self.trunk_top(), work, put) }
        }
    }
}

impl Tree {
    fn crown(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        match self.crown {
            Crown::Round => self.round(seed, x, z, work, put),
            Crown::Cone => self.cone(x, z, work, put),
            Crown::Blob => self.blob(seed, x, z, work, put),
            Crown::Droop => self.droop(seed, x, z, work, put),
            _ => self.bare(seed, x, z, work, put),
        }
    }

    /// The trunk from two blocks under the ground (so it never floats on a slope) up to `top`, with roots on giants.
    fn trunk(&self, x: i64, z: i64, top: i32, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        for y in self.base - 2..=top {
            work.step()?;
            for (dx, dz) in self.trunk_offsets() {
                work.step()?;
                put(x + dx, y, z + dz, self.log, Part::Solid, Facing::Up)?;
            }
        }
        if self.width >= 2 {
            self.roots(x, z, work, put)?;
        }
        Some(())
    }

    /// Buttress roots on giants: a short wedge out from each side, taller next to the trunk.
    fn roots(&self, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let edge = i64::from(self.width / 2 + 1);
        for (sx, sz) in [(1, 0), (-1, 0), (0, 1), (0, -1)] {
            work.step()?;
            for out in 0..2 {
                work.step()?;
                for y in self.base - 1..self.base + 2 - out {
                    work.step()?;
                    put(x + sx * (edge + i64::from(out)), y, z + sz * (edge + i64::from(out)), self.log, Part::Solid, Facing::Up)?;
                }
            }
        }
        Some(())
    }

    /// Where the trunk ends: a wide trunk stops below a cone's tip, where the rings are still wide enough to hide it.
    fn trunk_top(&self) -> i32 {
        if self.crown == Crown::Cone { self.top - 3 * (self.width - 1) } else { self.top }
    }

    /// Offsets of the trunk's columns: 1 wide is the spot itself, 2 wide grows east and south, 3 wide is centered.
    fn trunk_offsets(&self) -> impl Iterator<Item = (i64, i64)> {
        let low = -i64::from((self.width - 1) / 2);
        let high = i64::from(self.width / 2);
        (low..=high).flat_map(move |dz| (low..=high).map(move |dx| (dx, dz)))
    }

    fn round(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let r = f64::from(self.radius);
        self.ball(seed, (x as f64, f64::from(self.top), z as f64), r, work, put)?;
        Some(())
    }

    /// Rings narrowing to a tip, every third ring tucked in, from a quarter of the way up the trunk.
    fn cone(&self, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let [lowest, end] = self.cone_span();
        let tip = end - 1;
        for y in lowest..=tip {
            work.step()?;
            let t = f64::from(tip - y) / f64::from((tip - lowest).max(1));
            let tuck = if (tip - y) % 3 == 0 { 0.7 } else { 1.0 };
            // Rings around a wide trunk stay wide enough to hide it.
            let least = if y <= self.trunk_top() { f64::from(self.width) } else { 0.0 };
            let ring = (f64::from(self.radius) * t * tuck).max(least);
            self.disk(x, y, z, ring, work, put)?;
        }
        Some(())
    }

    fn cone_span(&self) -> [i32; 2] {
        [self.base + (self.top - self.base) / 4, self.top + 3]
    }

    /// A cloud of balls around the upper trunk, each held by a branch.
    fn blob(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        self.blob_balls(seed, x, z, |center, radius, branch| {
            if branch { self.branch(x, z, center, work, put)?; }
            self.ball(seed, center, radius, work, put)?;
            Some(())
        })?;
        Some(())
    }

    fn blob_balls(&self, seed: u64, x: i64, z: i64, mut emit: impl FnMut((f64, f64, f64), f64, bool) -> Option<()>) -> Option<()> {
        let r = f64::from(self.radius);
        let trunk = f64::from(self.top - self.base);
        let count = 3 + (roll(seed, CROWN, x, z, 0) * 3.0) as i64;
        for index in 0..count {
            let pick = |n: i64| roll(seed, CROWN, x, z, 1 + index * 4 + n);
            let angle = pick(1) * TAU;
            let out = r * 0.45 * pick(2);
            let center = (x as f64 + out * angle.cos(), f64::from(self.top) - trunk * 0.3 * pick(3), z as f64 + out * angle.sin());
            emit(center, r * (0.45 + 0.15 * pick(4)), true)?;
        }
        emit((x as f64, f64::from(self.top + 1), z as f64), r * 0.6, false)
    }

    fn umbrella_span(&self) -> [i32; 2] {
        [self.top, self.top + 2]
    }

    /// Acacia: the trunk leans for its last third, under a wide flat canopy.
    fn umbrella(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let lean = f64::from(self.radius) / 3.0;
        let (lx, lz) = self.leaning_trunk(seed, x, z, lean, work, put)?;
        let canopy = f64::from(self.radius) - lean;
        let [bottom, top] = self.umbrella_span();
        for (y, shrink) in [(top - 1, 0.0), (bottom, 1.5)] {
            work.step()?;
            self.ragged_disk(seed, (x + lx, y, z + lz), canopy - shrink, work, put)?;
        }
        Some(())
    }

    /// The trunk, leaning `lean` blocks sideways over its last third. Returns where its top ends up.
    fn leaning_trunk(&self, seed: u64, x: i64, z: i64, lean: f64, work: &QueryWork<'_>, put: &mut Put) -> Option<(i64, i64)> {
        let lean_from = self.top - (self.top - self.base) / 3;
        let angle = roll(seed, CROWN, x, z, 0) * TAU;
        let (lx, lz) = ((lean * angle.cos()).round() as i64, (lean * angle.sin()).round() as i64);
        self.trunk(x, z, lean_from, work, put)?;
        let steps = self.top - lean_from;
        for step in 1..=steps {
            work.step()?;
            let t = f64::from(step) / f64::from(steps);
            let (sx, sz) = ((lx as f64 * t).round() as i64, (lz as f64 * t).round() as i64);
            put(x + sx, lean_from + step, z + sz, self.log, Part::Solid, Facing::Up)?;
        }
        Some((lx, lz))
    }

    /// Willow: a round crown with strands of leaves hanging from its underside.
    fn droop(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let r = f64::from(self.radius);
        let crown = f64::from(self.top);
        self.ball(seed, (x as f64, crown, z as f64), r, work, put)?;
        let reach = r.ceil() as i64;
        for (dx, dz) in (-reach..=reach).flat_map(|dz| (-reach..=reach).map(move |dx| (dx, dz))) {
            work.step()?;
            let out = ((dx * dx + dz * dz) as f64).sqrt();
            let pick = |n: i64| roll(seed, CROWN, x + dx, z + dz, n);
            if out >= r * STRANDS_FROM && out <= r && pick(1) < STRAND_SHARE {
                self.strand((x + dx, z + dz), crown - (r * r * 0.85 - out * out).max(0.0).sqrt() / 1.15, pick(2), work, put)?;
            }
        }
        Some(())
    }

    /// One strand of leaves hanging from the crown's underside at `underside` (as
    /// `ball` draws it at its thinnest), its length rolled from `length_roll`.
    fn strand(&self, (x, z): (i64, i64), underside: f64, length_roll: f64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let from = underside.round() as i32;
        let length = 2 + (length_roll * f64::from(self.radius) * STRAND_LENGTH) as i32;
        for y in from - length..=from {
            work.step()?;
            put(x, y, z, self.leaves, Part::Soft, Facing::Up)?;
        }
        Some(())
    }

    /// Palm: a trunk leaning a little, a tuft on top, and fronds arching out and down from it.
    fn palm(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let (lx, lz) = self.leaning_trunk(seed, x, z, f64::from(self.radius) / 4.0, work, put)?;
        let (x, z) = (x + lx, z + lz);
        for (dx, dy, dz) in [(0, 1, 0), (1, 1, 0), (-1, 1, 0), (0, 1, 1), (0, 1, -1), (0, 2, 0)] {
            work.step()?;
            put(x + dx, self.top + dy, z + dz, self.leaves, Part::Soft, Facing::Up)?;
        }
        let r = f64::from(self.radius);
        let fronds = 6 + (roll(seed, CROWN, x, z, 1) * 3.0) as i64;
        // Fine enough steps that the drooping tip never skips a block.
        let steps = (r * 3.0).ceil() as i32;
        for frond in 0..fronds {
            work.step()?;
            let angle = (frond as f64 + 0.5 * roll(seed, CROWN, x, z, 2 + frond)) / fronds as f64 * TAU;
            let (along_x, along_z) = (angle.cos(), angle.sin());
            for step in 1..=steps {
                work.step()?;
                let t = f64::from(step) / f64::from(steps);
                // Up a little near the trunk, then down toward the tip.
                let y = f64::from(self.top) + 1.0 + r * (0.4 * t - 1.1 * t * t);
                let (fx, fz) = (x as f64 + along_x * r * t, z as f64 + along_z * r * t);
                put(fx.round() as i64, y.round() as i32, fz.round() as i64, self.leaves, Part::Soft, Facing::Up)?;
                if (0.2..0.85).contains(&t) {
                    for side in [-1.0, 1.0] {
                        work.step()?;
                        let (sx, sz) = (fx - along_z * side, fz + along_x * side);
                        put(sx.round() as i64, y.round() as i32, sz.round() as i64, self.leaves, Part::Soft, Facing::Up)?;
                    }
                }
            }
        }
        Some(())
    }

    /// Dead tree: two short stubs near the top.
    fn bare(&self, seed: u64, x: i64, z: i64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let length = i64::from(self.radius.clamp(1, 2));
        let side = if roll(seed, CROWN, x, z, 0) < 0.5 { 1 } else { -1 };
        for out in 1..=length {
            work.step()?;
            put(x + side * out, self.top - 2, z, self.log, Part::Solid, self.rotation.facing_against(Facing::East))?;
            put(x, self.top - 4, z - side * out, self.log, Part::Solid, self.rotation.facing_against(Facing::South))?;
        }
        Some(())
    }

    /// A straight line of logs from the trunk out to a crown blob's center.
    fn branch(&self, x: i64, z: i64, (cx, cy, cz): (f64, f64, f64), work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let start = (x as f64, cy - 2.0, z as f64);
        let steps = ((cx - start.0).abs().max((cz - start.2).abs()).max(2.0)).ceil() as i32;
        let delta = [cx - start.0, cy - start.1, cz - start.2];
        let axis = (0..3).max_by(|&a, &b| delta[a].abs().total_cmp(&delta[b].abs())).expect("three axes");
        let facing = self.rotation.facing_against([Facing::East, Facing::Up, Facing::South][axis]);
        for step in 0..=steps {
            work.step()?;
            let t = f64::from(step) / f64::from(steps);
            let at = |a: f64, b: f64| (a + (b - a) * t).round();
            put(at(start.0, cx) as i64, at(start.1, cy) as i32, at(start.2, cz) as i64, self.log, Part::Solid, facing)?;
        }
        Some(())
    }

    /// A slightly flattened ball of leaves with a ragged edge.
    fn ball(&self, seed: u64, (cx, cy, cz): (f64, f64, f64), r: f64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let reach = r.ceil() as i64;
        let [bottom, top] = ball_span(cy, r);
        for by in bottom..top {
            work.step()?;
            for dz in -reach..=reach {
                work.step()?;
                for dx in -reach..=reach {
                    work.step()?;
                    let (bx, bz) = (cx.round() as i64 + dx, cz.round() as i64 + dz);
                    let (fx, fy, fz) = (bx as f64 - cx, f64::from(by) - cy, bz as f64 - cz);
                    let edge = r * r * (0.85 + 0.3 * roll(seed, SHAPE, bx, i64::from(by), bz));
                    if fx * fx + fz * fz + (fy * 1.15).powi(2) <= edge {
                        put(bx, by, bz, self.leaves, Part::Soft, Facing::Up)?;
                    }
                }
            }
        }
        Some(())
    }

    fn disk(&self, x: i64, y: i32, z: i64, r: f64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let reach = r.ceil() as i64;
        for dz in -reach..=reach {
            work.step()?;
            for dx in -reach..=reach {
                work.step()?;
                if (dx * dx + dz * dz) as f64 <= r * r + 0.5 {
                    put(x + dx, y, z + dz, self.leaves, Part::Soft, Facing::Up)?;
                }
            }
        }
        Some(())
    }

    fn ragged_disk(&self, seed: u64, (x, y, z): (i64, i32, i64), r: f64, work: &QueryWork<'_>, put: &mut Put) -> Option<()> {
        let reach = r.ceil() as i64;
        for dz in -reach..=reach {
            work.step()?;
            for dx in -reach..=reach {
                work.step()?;
                let edge = r * r * (0.8 + 0.3 * roll(seed, SHAPE, x + dx, i64::from(y), z + dz));
                if (dx * dx + dz * dz) as f64 <= edge {
                    put(x + dx, y, z + dz, self.leaves, Part::Soft, Facing::Up)?;
                }
            }
        }
        Some(())
    }
}

fn ball_span(y: f64, radius: f64) -> [i32; 2] {
    let center = y.round() as i32;
    let reach = radius.ceil() as i32;
    [center - reach, center + reach + 1]
}
