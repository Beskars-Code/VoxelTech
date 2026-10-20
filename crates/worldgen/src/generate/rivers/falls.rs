//! A river's ledge and plunge pool, fixed once from its drainage segment.

use super::super::noise::smoothstep;
use super::super::random::roll;

const FALLS: u64 = 560;
const MIN_DROP: f64 = 14.0;
const FALL_CHANCE: f64 = 0.55;

#[derive(Clone, Copy)]
pub(super) enum RiverSurface {
    Stream(f64),
    Falling { top: f64, bottom: f64 },
}

impl RiverSurface {
    pub fn top(self) -> f64 {
        match self { Self::Stream(level) => level, Self::Falling { top, .. } => top }
    }

    pub fn bed(self) -> f64 {
        match self { Self::Stream(level) => level, Self::Falling { bottom, .. } => bottom }
    }
}

#[derive(Clone, Copy)]
pub(super) struct Fall {
    lip: f64,
    width: f64,
    drop: f64,
}

impl Fall {
    pub fn choose(seed: u64, segment: (usize, usize), levels: (f64, f64), points: &[(f64, f64)], elevation: &impl Fn(f64, f64) -> f64) -> Option<Self> {
        let (upper, lower) = levels;
        let pick = roll(seed, FALLS, segment.0 as i64, segment.1 as i64, 0);
        if upper - lower < MIN_DROP || pick >= FALL_CHANCE {
            return None;
        }
        let length: f64 = points.windows(2).map(|piece| (piece[1].0 - piece[0].0).hypot(piece[1].1 - piece[0].1)).sum();
        let width = 4.0 / length;
        let jitter = roll(seed, FALLS, segment.0 as i64, segment.1 as i64, 1) * 0.02;
        let lip = (0..5).map(|step| 0.58 + f64::from(step) * 0.06 + jitter)
            .filter_map(|share| supported_drop(points, share, width, upper, elevation).map(|drop| (share, drop)))
            .max_by(|a, b| a.1.total_cmp(&b.1))?.0;
        Some(Self { lip, width, drop: (upper - lower) * 0.8 })
    }

    pub fn surface(&self, upper: f64, lower: f64, share: f64) -> RiverSurface {
        let top = upper - (upper - lower - self.drop) * share;
        if share < self.lip { return RiverSurface::Stream(top); }
        let bottom = top - self.drop;
        if share < self.lip + self.width { return RiverSurface::Falling { top, bottom }; }
        RiverSurface::Stream(bottom)
    }

    pub fn pool(&self, share: f64) -> f64 {
        let start = self.lip + self.width;
        smoothstep(start, start + 0.025, share) * smoothstep(start + 0.13, start + 0.055, share)
    }
}

fn supported_drop(points: &[(f64, f64)], share: f64, width: f64, upper: f64, elevation: &impl Fn(f64, f64) -> f64) -> Option<f64> {
    let before = point(points, share - width);
    let after = point(points, share + width);
    let before = elevation(before.0, before.1);
    let after = elevation(after.0, after.1);
    (before >= upper - 2.0).then_some(before - after)
}

fn point(points: &[(f64, f64)], share: f64) -> (f64, f64) {
    let at = share * (points.len() - 1) as f64;
    let piece = (at.floor() as usize).min(points.len() - 2);
    let along = at - piece as f64;
    let (a, b) = (points[piece], points[piece + 1]);
    (a.0 + (b.0 - a.0) * along, a.1 + (b.1 - a.1) * along)
}
