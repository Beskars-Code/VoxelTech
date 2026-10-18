//! Paths over the ground: which blocks a creature can stand in, and a search
//! from where it stands toward a goal, stepping up one block, dropping up to
//! three, and never cutting a corner. It searches a bounded number of blocks,
//! so a creature far from its goal walks as near as it found.

use std::cmp::Ordering;
use std::collections::{BinaryHeap, HashMap};

use crate::senses::{Block, Senses};

/// The most blocks one search looks at.
const BUDGET: usize = 360;
/// The most it climbs or drops in one step.
const STEP_UP: i32 = 1;
const DROP: i32 = 3;
/// Searches lean toward the goal: faster, a little less short.
const GREED: f64 = 1.4;

/// A creature's size in blocks, as paths need it.
#[derive(Clone, Copy)]
pub(crate) struct Walker {
    /// Blocks of headroom it needs.
    pub height: i32,
}

impl Walker {
    pub(crate) fn of(body: &content::Body) -> Self {
        Self { height: (f64::from(body.height) - 0.01).ceil().max(1.0) as i32 }
    }
}

/// The block holding a point.
pub(crate) fn cell([x, y, z]: [f64; 3]) -> [i32; 3] {
    [x.floor() as i32, y.floor() as i32, z.floor() as i32]
}

/// The feet point at the middle of a block's floor.
pub(crate) fn center([x, y, z]: [i32; 3]) -> [f64; 3] {
    [f64::from(x) + 0.5, f64::from(y), f64::from(z) + 0.5]
}

/// Whether the walker fits standing in `at`: open blocks for its height, out of water, solid ground below.
pub(crate) fn stands(senses: &impl Senses, walker: Walker, at: [i32; 3]) -> bool {
    senses.block([at[0], at[1] - 1, at[2]]) == Block::Solid && clear(senses, walker, at, false)
}

/// Whether the walker's height above `at` is open (and out of water, unless `wet` allows it).
fn clear(senses: &impl Senses, walker: Walker, at: [i32; 3], wet: bool) -> bool {
    (0..walker.height).all(|up| match senses.block([at[0], at[1] + up, at[2]]) {
        Block::Open => true,
        Block::Liquid => wet,
        Block::Solid => false,
    })
}

/// Where the walker stands near `at`, looking up to `up` blocks above and `down` below; None when nowhere.
pub(crate) fn standing_near(senses: &impl Senses, walker: Walker, at: [i32; 3], up: i32, down: i32) -> Option<[i32; 3]> {
    (-down..=up).rev().map(|dy| [at[0], at[1] + dy, at[2]]).find(|&spot| stands(senses, walker, spot))
}

/// The block it stands in now: its feet's block, or one above or below when that one does not fit.
pub(crate) fn start(senses: &impl Senses, walker: Walker, feet: [f64; 3]) -> [i32; 3] {
    let here = cell([feet[0], feet[1] + 0.01, feet[2]]);
    [here, [here[0], here[1] + 1, here[2]], [here[0], here[1] - 1, here[2]]].into_iter().find(|&spot| stands(senses, walker, spot)).unwrap_or(here)
}

/// What a search looks for: `distance` (lower is better) of a block from it, and whether a block will do.
pub(crate) trait Goal {
    fn distance(&self, at: [i32; 3]) -> f64;
    fn reached(&self, at: [i32; 3]) -> bool;
}

/// Reaching one block, or coming within `near` blocks of it.
pub(crate) struct Toward {
    pub to: [i32; 3],
    pub near: f64,
}

impl Goal for Toward {
    fn distance(&self, at: [i32; 3]) -> f64 {
        let [dx, dy, dz] = [0, 1, 2].map(|axis| f64::from(at[axis] - self.to[axis]).abs());
        let (long, short) = if dx > dz { (dx, dz) } else { (dz, dx) };
        long + short * 0.414 + dy * 0.5
    }

    fn reached(&self, at: [i32; 3]) -> bool {
        self.distance(at) <= self.near
    }
}

/// Getting at least `distance` blocks across from `from`.
pub(crate) struct Away {
    pub from: [f64; 3],
    pub distance: f64,
}

impl Goal for Away {
    fn distance(&self, at: [i32; 3]) -> f64 {
        let [x, _, z] = center(at);
        let [east, south] = [x - self.from[0], z - self.from[2]];
        (self.distance - (east * east + south * south).sqrt()).max(0.0)
    }

    fn reached(&self, at: [i32; 3]) -> bool {
        self.distance(at) <= 0.0
    }
}

/// The blocks from `from` toward `goal`, `from` first, or toward the nearest block to it the search found;
/// just `from` when it could not move at all.
pub(crate) fn search(senses: &impl Senses, walker: Walker, from: [i32; 3], goal: &impl Goal) -> Vec<[i32; 3]> {
    let mut came_from: HashMap<[i32; 3], [i32; 3]> = HashMap::new();
    let mut cost: HashMap<[i32; 3], f64> = HashMap::from([(from, 0.0)]);
    let mut open = BinaryHeap::from([Open { at: from, rank: goal.distance(from) * GREED }]);
    let mut best = (goal.distance(from), from);
    let mut looked = 0;
    while let Some(Open { at, .. }) = open.pop() {
        if goal.reached(at) {
            best = (0.0, at);
            break;
        }
        looked += 1;
        if looked > BUDGET {
            break;
        }
        let spent = cost[&at];
        for (next, step) in neighbors(senses, walker, at) {
            let total = spent + step;
            if cost.get(&next).is_some_and(|known| *known <= total) {
                continue;
            }
            cost.insert(next, total);
            came_from.insert(next, at);
            let left = goal.distance(next);
            if left < best.0 {
                best = (left, next);
            }
            open.push(Open { at: next, rank: total + left * GREED });
        }
    }
    let mut path = vec![best.1];
    while let Some(&before) = came_from.get(path.last().expect("starts with one")) {
        path.push(before);
    }
    path.reverse();
    path
}

/// The blocks one step from `at`, and what each step costs.
fn neighbors(senses: &impl Senses, walker: Walker, at: [i32; 3]) -> Vec<([i32; 3], f64)> {
    let mut next = Vec::with_capacity(8);
    for (dx, dz) in [(1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (1, -1), (-1, 1), (-1, -1)] {
        let diagonal = dx != 0 && dz != 0;
        // A diagonal step needs both blocks beside it open, so it never cuts a corner.
        if diagonal && !(clear(senses, walker, [at[0] + dx, at[1], at[2]], false) && clear(senses, walker, [at[0], at[1], at[2] + dz], false)) {
            continue;
        }
        let base = if diagonal { std::f64::consts::SQRT_2 } else { 1.0 };
        for rise in (-DROP..=STEP_UP).rev() {
            let to = [at[0] + dx, at[1] + rise, at[2] + dz];
            if rise > 0 && !clear(senses, walker, [at[0], at[1] + rise, at[2]], false) {
                continue;
            }
            if !stands(senses, walker, to) {
                // Dropping: the block it steps out over must be open to fall through.
                if rise <= 0 && senses.block(to) == Block::Solid {
                    break;
                }
                continue;
            }
            if rise < 0 && !(rise + 1..=0).all(|dy| clear(senses, walker, [to[0], at[1] + dy, to[2]], false)) {
                break;
            }
            next.push((to, base + if rise > 0 { 0.6 } else { -0.2 * f64::from(rise) }));
            break;
        }
    }
    next
}

/// A path's blocks as route points: where the path turns or changes height, and its end.
pub(crate) fn corners(path: &[[i32; 3]]) -> Vec<[f64; 3]> {
    let mut points: Vec<[f64; 3]> = Vec::new();
    for (index, &at) in path.iter().enumerate() {
        let keep = match (index.checked_sub(1).map(|before| path[before]), path.get(index + 1)) {
            (Some(before), Some(after)) => {
                let into = [at[0] - before[0], at[1] - before[1], at[2] - before[2]];
                let out = [after[0] - at[0], after[1] - at[1], after[2] - at[2]];
                into != out || into[1] != 0
            }
            _ => true,
        };
        if keep {
            points.push(center(at));
        }
    }
    points
}

/// A path's blocks as hops of at most `length` blocks, each landing on a block of the path.
pub(crate) fn hops(path: &[[i32; 3]], length: f64) -> Vec<[f64; 3]> {
    let Some(&first) = path.first() else { return Vec::new() };
    let mut points = vec![center(first)];
    let mut from = first;
    for (index, &at) in path.iter().enumerate().skip(1) {
        let [east, south] = [f64::from(at[0] - from[0]), f64::from(at[2] - from[2])];
        let last = index + 1 == path.len();
        let too_far = path.get(index + 1).is_some_and(|after| {
            let [east, south] = [f64::from(after[0] - from[0]), f64::from(after[2] - from[2])];
            east * east + south * south > length * length
        });
        // A hop lands where the ground changes height, so it never jumps through a step.
        let height_changes = path.get(index + 1).is_some_and(|after| after[1] != at[1]) || at[1] != from[1];
        if last || too_far || height_changes || east * east + south * south >= length * length {
            points.push(center(at));
            from = at;
        }
    }
    points
}

struct Open {
    at: [i32; 3],
    rank: f64,
}

impl PartialEq for Open {
    fn eq(&self, other: &Self) -> bool {
        self.rank == other.rank
    }
}
impl Eq for Open {}
impl PartialOrd for Open {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}
impl Ord for Open {
    /// Lowest rank first, out of a max-heap.
    fn cmp(&self, other: &Self) -> Ordering {
        other.rank.total_cmp(&self.rank)
    }
}
