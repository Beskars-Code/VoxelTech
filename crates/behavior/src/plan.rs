//! A plan: the route a creature takes and what it does once there.

use movement::{Gait, Route};

use crate::senses::PlayerId;

#[derive(Clone, Debug, PartialEq)]
pub struct Plan {
    pub gait: Gait,
    /// Blocks per second (see `movement::Route`).
    pub speed: f64,
    /// Hopping: seconds on the ground before each hop.
    pub rest: f64,
    /// Flying: whether it lands on the last point.
    pub lands: bool,
    /// Where its feet go, the first where it is now.
    pub points: Vec<[f64; 3]>,
    /// Degrees it faces once there, from east toward south.
    pub yaw: f32,
    /// A player it looks at once there.
    pub watching: Option<PlayerId>,
    /// What it does once there: bit `n` for `content::ACTIONS[n]` (sitting, eating).
    pub actions: u32,
}

impl Plan {
    /// Staying where it is (on the ground, or hovering while flying), facing `yaw`.
    pub fn stay(at: [f64; 3], flying: bool, yaw: f32) -> Self {
        let gait = if flying { Gait::Fly } else { Gait::Walk };
        Self { gait, speed: 1.0, rest: 0.0, lands: false, points: vec![at], yaw, watching: None, actions: 0 }
    }

    /// Going through `points` (the first where it is now), facing the way it went at the end.
    pub fn go(gait: Gait, speed: f64, rest: f64, points: Vec<[f64; 3]>) -> Self {
        let yaw = match points.as_slice() {
            [.., before, last] => yaw_toward(*before, *last),
            _ => 0.0,
        };
        Self { gait, speed, rest, lands: false, points, yaw, watching: None, actions: 0 }
    }

    pub fn route(&self) -> Route<'_> {
        Route { gait: self.gait, speed: self.speed, rest: self.rest, lands: self.lands, points: &self.points }
    }

    /// Where it ends up.
    pub fn end(&self) -> [f64; 3] {
        *self.points.last().expect("a plan has at least one point")
    }
}

/// Degrees from east toward south, looking from `from` toward `to`; 0 when they are in one spot.
pub(crate) fn yaw_toward(from: [f64; 3], to: [f64; 3]) -> f32 {
    let [east, south] = [to[0] - from[0], to[2] - from[2]];
    if east * east + south * south < 1e-6 { 0.0 } else { south.atan2(east).to_degrees() as f32 }
}

/// The action bit of `name` in `content::ACTIONS`.
pub(crate) fn action(name: &str) -> u32 {
    1 << content::ACTIONS.iter().position(|action| *action == name).expect("one of content::ACTIONS")
}
