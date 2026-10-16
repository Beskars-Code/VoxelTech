//! Trees: a trunk 1 to 3 blocks wide, flared roots on giants, and a crown
//! (round, cone, blob, umbrella, drooping willow, palm fronds, or none).

use std::f64::consts::TAU;

use content::{Crown, TreeShape};

use super::{CanopySpan, Drawing, FeatureKind, Part, Put, size};
use crate::generate::palette::Palette;
use crate::generate::random::{CROWN, SHAPE, roll};

/// Willow strands hang from the outer part of the crown (past this share of
/// its radius), from about this share of the columns there, and reach down up
/// to this share of the radius.
const STRANDS_FROM: f64 = 0.5;
const STRAND_SHARE: f64 = 0.55;
const STRAND_LENGTH: f64 = 0.9;

pub struct TreeKind {
    log: u16,
    leaves: u16,
    trunk_height: [u32; 2],
    width: i32,
    crown: Crown,
    crown_radius: [u32; 2],
}

/// One tree with its size rolled. Heights are world y; `top` is the trunk's highest block.
struct Tree {
    log: u16,
    leaves: u16,
    base: i32,
    top: i32,
    width: i32,
    crown: Crown,
    radius: i32,
}

impl TreeKind {
    pub fn new(shape: &TreeShape, palette: &Palette) -> Result<Self, String> {
        Ok(Self {
            log: palette.number(&shape.log)?,
            leaves: palette.number(&shape.leaves)?,
            trunk_height: shape.trunk_height,
            width: shape.trunk_width as i32,
            crown: shape.crown,
            crown_radius: shape.crown_radius,
        })
    }
}

impl FeatureKind for TreeKind {
    fn place(&self, roll_at: &dyn Fn(i64) -> f64, base: i32) -> Box<dyn Drawing> {
        let trunk = size(roll_at(0), self.trunk_height);
        Box::new(Tree {
            log: self.log,
            leaves: self.leaves,
            base,
            top: base + trunk - 1,
            width: self.width,
            crown: self.crown,
            radius: size(roll_at(1), self.crown_radius),
        })
    }
}

impl Drawing for Tree {
    fn top(&self) -> i32 {
        self.top + self.radius + 2
    }

    fn marker(&self) -> u16 {
        if self.crown == Crown::None { self.log } else { self.leaves }
    }

    fn canopy(&self, seed: u64, x: i64, z: i64) -> Option<CanopySpan> {
        let [bottom, top] = match self.crown {
            Crown::Round => ball_span(f64::from(self.top), f64::from(self.radius)),
            Crown::Cone => self.cone_span(),
            Crown::Blob => self.blob_span(seed, x, z),
            Crown::Umbrella => self.umbrella_span(),
            Crown::Droop => self.droop_span(),
            Crown::Palm => self.palm_span(),
            Crown::None => return None,
        };
        Some(CanopySpan { bottom, top, leaves: self.leaves })
    }

    fn blocks(&self, seed: u64, x: i64, z: i64, put: &mut Put) {
        match self.crown {
            Crown::Round => self.round(seed, x, z, put),
            Crown::Cone => self.cone(x, z, put),
            Crown::Blob => self.blob(seed, x, z, put),
            Crown::Umbrella => return self.umbrella(seed, x, z, put),
            Crown::Droop => self.droop(seed, x, z, put),
            Crown::Palm => return self.palm(seed, x, z, put),
            Crown::None => self.bare(seed, x, z, put),
        }
        self.trunk(x, z, self.trunk_top(), put);
    }
}

impl Tree {
    /// The trunk from two blocks under the ground (so it never floats on a slope) up to `top`, with roots on giants.
    fn trunk(&self, x: i64, z: i64, top: i32, put: &mut Put) {
        let across = self.trunk_offsets();
        for y in self.base - 2..=top {
            for &(dx, dz) in &across {
                put(x + dx, y, z + dz, self.log, Part::Solid);
            }
        }
        if self.width >= 2 {
            self.roots(x, z, put);
        }
    }

    /// Buttress roots on giants: a short wedge out from each side, taller next to the trunk.
    fn roots(&self, x: i64, z: i64, put: &mut Put) {
        let edge = i64::from(self.width / 2 + 1);
        for (sx, sz) in [(1, 0), (-1, 0), (0, 1), (0, -1)] {
            for out in 0..2 {
                for y in self.base - 1..self.base + 2 - out {
                    put(x + sx * (edge + i64::from(out)), y, z + sz * (edge + i64::from(out)), self.log, Part::Solid);
                }
            }
        }
    }

    /// Where the trunk ends: a wide trunk stops below a cone's tip, where the rings are still wide enough to hide it.
    fn trunk_top(&self) -> i32 {
        if self.crown == Crown::Cone { self.top - 3 * (self.width - 1) } else { self.top }
    }

    /// Offsets of the trunk's columns: 1 wide is the spot itself, 2 wide grows east and south, 3 wide is centered.
    fn trunk_offsets(&self) -> Vec<(i64, i64)> {
        let low = -i64::from((self.width - 1) / 2);
        let high = i64::from(self.width / 2);
        (low..=high).flat_map(|dz| (low..=high).map(move |dx| (dx, dz))).collect()
    }

    fn round(&self, seed: u64, x: i64, z: i64, put: &mut Put) {
        let r = f64::from(self.radius);
        self.ball(seed, (x as f64, f64::from(self.top), z as f64), r, put);
    }

    /// Rings narrowing to a tip, every third ring tucked in, from a quarter of the way up the trunk.
    fn cone(&self, x: i64, z: i64, put: &mut Put) {
        let [lowest, end] = self.cone_span();
        let tip = end - 1;
        for y in lowest..=tip {
            let t = f64::from(tip - y) / f64::from((tip - lowest).max(1));
            let tuck = if (tip - y) % 3 == 0 { 0.7 } else { 1.0 };
            // Rings around a wide trunk stay wide enough to hide it.
            let least = if y <= self.trunk_top() { f64::from(self.width) } else { 0.0 };
            let ring = (f64::from(self.radius) * t * tuck).max(least);
            self.disk(x, y, z, ring, put);
        }
    }

    fn cone_span(&self) -> [i32; 2] {
        [self.base + (self.top - self.base) / 4, self.top + 3]
    }

    /// A cloud of balls around the upper trunk, each held by a branch.
    fn blob(&self, seed: u64, x: i64, z: i64, put: &mut Put) {
        self.blob_balls(seed, x, z, |center, radius, branch| {
            if branch { self.branch(x, z, center, put); }
            self.ball(seed, center, radius, put);
        });
    }

    fn blob_balls(&self, seed: u64, x: i64, z: i64, mut emit: impl FnMut((f64, f64, f64), f64, bool)) {
        let r = f64::from(self.radius);
        let trunk = f64::from(self.top - self.base);
        let count = 3 + (roll(seed, CROWN, x, z, 0) * 3.0) as i64;
        for index in 0..count {
            let pick = |n: i64| roll(seed, CROWN, x, z, 1 + index * 4 + n);
            let angle = pick(1) * TAU;
            let out = r * 0.45 * pick(2);
            let center = (x as f64 + out * angle.cos(), f64::from(self.top) - trunk * 0.3 * pick(3), z as f64 + out * angle.sin());
            emit(center, r * (0.45 + 0.15 * pick(4)), true);
        }
        emit((x as f64, f64::from(self.top + 1), z as f64), r * 0.6, false);
    }

    fn blob_span(&self, seed: u64, x: i64, z: i64) -> [i32; 2] {
        let mut span = [i32::MAX, i32::MIN];
        self.blob_balls(seed, x, z, |(_, y, _), radius, _| {
            let [bottom, top] = ball_span(y, radius);
            span = [span[0].min(bottom), span[1].max(top)];
        });
        span
    }

    fn umbrella_span(&self) -> [i32; 2] {
        [self.top, self.top + 2]
    }

    /// Acacia: the trunk leans for its last third, under a wide flat canopy.
    fn umbrella(&self, seed: u64, x: i64, z: i64, put: &mut Put) {
        let lean = f64::from(self.radius) / 3.0;
        let (lx, lz) = self.leaning_trunk(seed, x, z, lean, put);
        let canopy = f64::from(self.radius) - lean;
        let [bottom, top] = self.umbrella_span();
        for (y, shrink) in [(top - 1, 0.0), (bottom, 1.5)] {
            self.ragged_disk(seed, (x + lx, y, z + lz), canopy - shrink, put);
        }
    }

    /// The trunk, leaning `lean` blocks sideways over its last third. Returns where its top ends up.
    fn leaning_trunk(&self, seed: u64, x: i64, z: i64, lean: f64, put: &mut Put) -> (i64, i64) {
        let lean_from = self.top - (self.top - self.base) / 3;
        let angle = roll(seed, CROWN, x, z, 0) * TAU;
        let (lx, lz) = ((lean * angle.cos()).round() as i64, (lean * angle.sin()).round() as i64);
        self.trunk(x, z, lean_from, put);
        let steps = self.top - lean_from;
        for step in 1..=steps {
            let t = f64::from(step) / f64::from(steps);
            let (sx, sz) = ((lx as f64 * t).round() as i64, (lz as f64 * t).round() as i64);
            put(x + sx, lean_from + step, z + sz, self.log, Part::Solid);
        }
        (lx, lz)
    }

    /// Willow: a round crown with strands of leaves hanging from its underside.
    fn droop(&self, seed: u64, x: i64, z: i64, put: &mut Put) {
        let r = f64::from(self.radius);
        let crown = f64::from(self.top);
        self.ball(seed, (x as f64, crown, z as f64), r, put);
        let reach = r.ceil() as i64;
        for (dx, dz) in (-reach..=reach).flat_map(|dz| (-reach..=reach).map(move |dx| (dx, dz))) {
            let out = ((dx * dx + dz * dz) as f64).sqrt();
            let pick = |n: i64| roll(seed, CROWN, x + dx, z + dz, n);
            if out >= r * STRANDS_FROM && out <= r && pick(1) < STRAND_SHARE {
                self.strand((x + dx, z + dz), crown - (r * r * 0.85 - out * out).max(0.0).sqrt() / 1.15, pick(2), put);
            }
        }
    }

    /// One strand of leaves hanging from the crown's underside at `underside` (as
    /// `ball` draws it at its thinnest), its length rolled from `length_roll`.
    fn strand(&self, (x, z): (i64, i64), underside: f64, length_roll: f64, put: &mut Put) {
        let from = underside.round() as i32;
        let length = 2 + (length_roll * f64::from(self.radius) * STRAND_LENGTH) as i32;
        for y in from - length..=from {
            put(x, y, z, self.leaves, Part::Soft);
        }
    }

    fn droop_span(&self) -> [i32; 2] {
        let [bottom, top] = ball_span(f64::from(self.top), f64::from(self.radius));
        [bottom - 2 - (f64::from(self.radius) * STRAND_LENGTH).ceil() as i32, top]
    }

    /// Palm: a trunk leaning a little, a tuft on top, and fronds arching out and down from it.
    fn palm(&self, seed: u64, x: i64, z: i64, put: &mut Put) {
        let (lx, lz) = self.leaning_trunk(seed, x, z, f64::from(self.radius) / 4.0, put);
        let (x, z) = (x + lx, z + lz);
        for (dx, dy, dz) in [(0, 1, 0), (1, 1, 0), (-1, 1, 0), (0, 1, 1), (0, 1, -1), (0, 2, 0)] {
            put(x + dx, self.top + dy, z + dz, self.leaves, Part::Soft);
        }
        let r = f64::from(self.radius);
        let fronds = 6 + (roll(seed, CROWN, x, z, 1) * 3.0) as i64;
        // Fine enough steps that the drooping tip never skips a block.
        let steps = (r * 3.0).ceil() as i32;
        for frond in 0..fronds {
            let angle = (frond as f64 + 0.5 * roll(seed, CROWN, x, z, 2 + frond)) / fronds as f64 * TAU;
            let (along_x, along_z) = (angle.cos(), angle.sin());
            for step in 1..=steps {
                let t = f64::from(step) / f64::from(steps);
                // Up a little near the trunk, then down toward the tip.
                let y = f64::from(self.top) + 1.0 + r * (0.4 * t - 1.1 * t * t);
                let (fx, fz) = (x as f64 + along_x * r * t, z as f64 + along_z * r * t);
                put(fx.round() as i64, y.round() as i32, fz.round() as i64, self.leaves, Part::Soft);
                if (0.2..0.85).contains(&t) {
                    for side in [-1.0, 1.0] {
                        let (sx, sz) = (fx - along_z * side, fz + along_x * side);
                        put(sx.round() as i64, y.round() as i32, sz.round() as i64, self.leaves, Part::Soft);
                    }
                }
            }
        }
    }

    fn palm_span(&self) -> [i32; 2] {
        [self.top + 1 - (f64::from(self.radius) * 0.7).ceil() as i32 - 1, self.top + 3]
    }

    /// Dead tree: two short stubs near the top.
    fn bare(&self, seed: u64, x: i64, z: i64, put: &mut Put) {
        let length = i64::from(self.radius.clamp(1, 2));
        let side = if roll(seed, CROWN, x, z, 0) < 0.5 { 1 } else { -1 };
        for out in 1..=length {
            put(x + side * out, self.top - 2, z, self.log, Part::Solid);
            put(x, self.top - 4, z - side * out, self.log, Part::Solid);
        }
    }

    /// A straight line of logs from the trunk out to a crown blob's center.
    fn branch(&self, x: i64, z: i64, (cx, cy, cz): (f64, f64, f64), put: &mut Put) {
        let start = (x as f64, cy - 2.0, z as f64);
        let steps = ((cx - start.0).abs().max((cz - start.2).abs()).max(2.0)).ceil() as i32;
        for step in 0..=steps {
            let t = f64::from(step) / f64::from(steps);
            let at = |a: f64, b: f64| (a + (b - a) * t).round();
            put(at(start.0, cx) as i64, at(start.1, cy) as i32, at(start.2, cz) as i64, self.log, Part::Solid);
        }
    }

    /// A slightly flattened ball of leaves with a ragged edge.
    fn ball(&self, seed: u64, (cx, cy, cz): (f64, f64, f64), r: f64, put: &mut Put) {
        let reach = r.ceil() as i64;
        let [bottom, top] = ball_span(cy, r);
        for by in bottom..top {
            for dz in -reach..=reach {
                for dx in -reach..=reach {
                    let (bx, bz) = (cx.round() as i64 + dx, cz.round() as i64 + dz);
                    let (fx, fy, fz) = (bx as f64 - cx, f64::from(by) - cy, bz as f64 - cz);
                    let edge = r * r * (0.85 + 0.3 * roll(seed, SHAPE, bx, i64::from(by), bz));
                    if fx * fx + fz * fz + (fy * 1.15).powi(2) <= edge {
                        put(bx, by, bz, self.leaves, Part::Soft);
                    }
                }
            }
        }
    }

    fn disk(&self, x: i64, y: i32, z: i64, r: f64, put: &mut Put) {
        let reach = r.ceil() as i64;
        for dz in -reach..=reach {
            for dx in -reach..=reach {
                if (dx * dx + dz * dz) as f64 <= r * r + 0.5 {
                    put(x + dx, y, z + dz, self.leaves, Part::Soft);
                }
            }
        }
    }

    fn ragged_disk(&self, seed: u64, (x, y, z): (i64, i32, i64), r: f64, put: &mut Put) {
        let reach = r.ceil() as i64;
        for dz in -reach..=reach {
            for dx in -reach..=reach {
                let edge = r * r * (0.8 + 0.3 * roll(seed, SHAPE, x + dx, i64::from(y), z + dz));
                if (dx * dx + dz * dz) as f64 <= edge {
                    put(x + dx, y, z + dz, self.leaves, Part::Soft);
                }
            }
        }
    }
}

fn ball_span(y: f64, radius: f64) -> [i32; 2] {
    let center = y.round() as i32;
    let reach = radius.ceil() as i32;
    [center - reach, center + reach + 1]
}
