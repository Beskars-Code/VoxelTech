//! Routes: where a creature walks, hops or flies, from a start time through a
//! few points. The server plans them (`crates/behavior`) and stores them; the
//! game and the server read where the creature is at any moment from `sample`,
//! so a creature moves smoothly without the server sending positions. Like the
//! rest of this crate it uses only basic arithmetic and square roots.

use content::{Physics, Walk};

/// How a route is travelled.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Gait {
    /// Steps along the ground at `speed`, with a little jump up or down where the ground changes height.
    Walk,
    /// Hops from point to point (its walk's `hops`), resting `rest` seconds on the ground before each.
    Hop,
    /// Flies straight from point to point at `speed`.
    Fly,
}

#[derive(Clone, Copy, Debug)]
pub struct Route<'a> {
    pub gait: Gait,
    /// Blocks per second, across the ground walking, along the line flying. Hops go as fast as their jump carries them.
    pub speed: f64,
    /// Hopping: seconds on the ground before each hop.
    pub rest: f64,
    /// Flying: whether it lands on the last point (perching) instead of hovering there.
    pub lands: bool,
    /// Where its feet go, the first where it starts.
    pub points: &'a [[f64; 3]],
}

/// Where a creature is on its route, and how it moves there.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Sample {
    /// The point between its feet.
    pub position: [f64; 3],
    /// Blocks per second.
    pub velocity: [f64; 3],
    pub on_ground: bool,
    pub flying: bool,
    /// Whether it has reached the last point.
    pub arrived: bool,
}

/// Height of the little jump a walk makes onto a higher block, and over a drop, in blocks.
const STEP_UP_ARC: f64 = 0.35;
const STEP_DOWN_ARC: f64 = 0.1;
/// Below this height change a walk stays on the ground.
const LEVEL: f64 = 0.01;
/// A hop much shorter than its walk's hop length jumps lower, but never below this share of its jump speed.
const LOWEST_HOP: f64 = 0.55;

/// Where the creature is `seconds` after the route started (before it: at the start; after it: at the end).
pub fn sample(route: &Route, walk: &Walk, physics: &Physics, seconds: f64) -> Sample {
    let Some(&first) = route.points.first() else { return Sample::default() };
    let mut left = seconds.max(0.0);
    for pair in route.points.windows(2) {
        let leg = Leg::new(route, walk, physics, pair[0], pair[1]);
        if left < leg.seconds {
            return leg.at(left);
        }
        left -= leg.seconds;
    }
    let last = *route.points.last().unwrap_or(&first);
    let flying = route.gait == Gait::Fly && !route.lands;
    Sample { position: last, velocity: [0.0; 3], on_ground: !flying, flying, arrived: true }
}

/// How long the route takes, in seconds.
pub fn duration(route: &Route, walk: &Walk, physics: &Physics) -> f64 {
    route.points.windows(2).map(|pair| Leg::new(route, walk, physics, pair[0], pair[1]).seconds).sum()
}

/// One leg of a route, from one point to the next.
struct Leg {
    from: [f64; 3],
    to: [f64; 3],
    gait: Gait,
    /// Hopping: seconds resting before the jump.
    rest: f64,
    /// Seconds in motion (after any rest).
    moving: f64,
    seconds: f64,
    /// Walking: the arc's height over a step. Hopping: the jump's upward speed.
    lift: f64,
    gravity: f64,
}

impl Leg {
    fn new(route: &Route, walk: &Walk, physics: &Physics, from: [f64; 3], to: [f64; 3]) -> Self {
        let [east, south] = [to[0] - from[0], to[2] - from[2]];
        let across = (east * east + south * south).sqrt();
        let rise = to[1] - from[1];
        let gravity = f64::from(physics.gravity).max(1.0);
        let speed = route.speed.max(0.01);
        let (rest, moving, lift) = match route.gait {
            Gait::Fly => (0.0, (across * across + rise * rise).sqrt() / speed, 0.0),
            Gait::Walk if rise.abs() < LEVEL => (0.0, across / speed, 0.0),
            Gait::Walk => {
                let arc = if rise > 0.0 { STEP_UP_ARC } else { STEP_DOWN_ARC };
                let fall = (2.0 * (rise.abs() + 2.0 * arc) / gravity).sqrt();
                (0.0, (across / speed).max(fall), arc)
            }
            Gait::Hop => {
                let length = walk.hops.map_or(1.0, |hops| f64::from(hops.length));
                let share = (across / length).clamp(LOWEST_HOP * LOWEST_HOP, 1.0);
                // Fast enough to clear the rise with room to spare, however short the hop.
                let least = (2.0 * gravity * (rise.max(0.0) + 0.2)).sqrt();
                let jump = (f64::from(walk.jump_speed) * share.sqrt()).max(least);
                let air = (jump + (jump * jump - 2.0 * gravity * rise).max(0.0).sqrt()) / gravity;
                (route.rest.max(0.0), air, jump)
            }
        };
        let moving = moving.max(1e-3);
        Self { from, to, gait: route.gait, rest, moving, seconds: rest + moving, lift, gravity }
    }

    fn at(&self, seconds: f64) -> Sample {
        if seconds < self.rest {
            return Sample { position: self.from, velocity: [0.0; 3], on_ground: true, flying: false, arrived: false };
        }
        let time = seconds - self.rest;
        let share = time / self.moving;
        let mut position = [0.0; 3];
        let mut velocity = [0.0; 3];
        for axis in [0, 2] {
            position[axis] = self.from[axis] + (self.to[axis] - self.from[axis]) * share;
            velocity[axis] = (self.to[axis] - self.from[axis]) / self.moving;
        }
        let rise = self.to[1] - self.from[1];
        let (y, vy, on_ground) = match self.gait {
            Gait::Fly => (self.from[1] + rise * share, rise / self.moving, false),
            Gait::Walk if self.lift == 0.0 => (self.from[1], 0.0, true),
            Gait::Walk => {
                let arc = 4.0 * self.lift * share * (1.0 - share);
                let arc_speed = 4.0 * self.lift * (1.0 - 2.0 * share) / self.moving;
                (self.from[1] + rise * share + arc, rise / self.moving + arc_speed, false)
            }
            Gait::Hop => (self.from[1] + self.lift * time - self.gravity * time * time / 2.0, self.lift - self.gravity * time, false),
        };
        position[1] = y;
        velocity[1] = vy;
        Sample { position, velocity, on_ground, flying: self.gait == Gait::Fly, arrived: false }
    }
}
