//! Where each creature is going: a route from a start time (walking, hopping
//! or flying through a few points) and what it does once there. Public: the
//! game moves and animates every creature from it with `movement::sample`, the
//! same function the server reads a creature's position with.

use behavior::{PlayerId, Plan};
use content::{EntityType, Movement, Physics};
use movement::{Gait, Route, Sample};
use spacetimedb::{Identity, SpacetimeType, Timestamp};

#[derive(SpacetimeType, Clone, Copy, Debug, PartialEq)]
pub struct RoutePoint {
    pub x: f64,
    pub y: f64,
    pub z: f64,
}

#[derive(SpacetimeType, Clone, Copy, Debug, PartialEq, Eq)]
pub enum RouteGait {
    Walk,
    Hop,
    Fly,
}

#[spacetimedb::table(accessor = creature_route, public)]
#[derive(Clone)]
pub struct CreatureRoute {
    #[primary_key]
    pub creature_id: u64,
    #[index(btree)]
    pub world_id: u32,
    /// When it set off from the first point.
    pub started: Timestamp,
    pub gait: RouteGait,
    /// Blocks per second, and for hops the seconds it rests before each (see `movement::Route`).
    pub speed: f64,
    pub rest: f64,
    /// Flying: it lands on the last point instead of hovering there.
    pub lands: bool,
    /// Where its feet go, x east, y up, z south; the first is where it set off.
    pub points: Vec<RoutePoint>,
    /// Degrees it faces once there, from east toward south (unless it watches a player).
    pub yaw: f32,
    /// A player it looks at once there.
    pub watching: Option<Identity>,
    /// What it does once there: bit `n` for `content::ACTIONS[n]` (sitting, eating).
    pub actions: u32,
    /// How many times it has bitten, and been hurt: the game swings and flashes when these rise.
    pub bites: u32,
    pub hurts: u32,
    /// Its health ran out: the game tips it over, and the server removes it a moment later.
    pub dying: bool,
}

impl CreatureRoute {
    /// Standing at `at`, facing `yaw`.
    pub fn standing(creature_id: u64, world_id: u32, at: [f64; 3], yaw: f32, now: Timestamp) -> Self {
        Self {
            creature_id,
            world_id,
            started: now,
            gait: RouteGait::Walk,
            speed: 1.0,
            rest: 0.0,
            lands: false,
            points: vec![point(at)],
            yaw,
            watching: None,
            actions: 0,
            bites: 0,
            hurts: 0,
            dying: false,
        }
    }

    /// The same creature setting off on `plan` now.
    pub fn follow(self, plan: &Plan, now: Timestamp) -> Self {
        Self {
            started: now,
            gait: match plan.gait {
                Gait::Walk => RouteGait::Walk,
                Gait::Hop => RouteGait::Hop,
                Gait::Fly => RouteGait::Fly,
            },
            speed: plan.speed,
            rest: plan.rest,
            lands: plan.lands,
            points: plan.points.iter().copied().map(point).collect(),
            yaw: plan.yaw,
            watching: plan.watching.map(|id| Identity::from_byte_array(id.0)),
            actions: plan.actions,
            ..self
        }
    }

    /// Where the creature is on its route at `now`.
    pub fn sample(&self, entity: &EntityType, physics: &Physics, now: Timestamp) -> Sample {
        let points: Vec<[f64; 3]> = self.points.iter().map(|point| [point.x, point.y, point.z]).collect();
        let gait = match self.gait {
            RouteGait::Walk => Gait::Walk,
            RouteGait::Hop => Gait::Hop,
            RouteGait::Fly => Gait::Fly,
        };
        let route = Route { gait, speed: self.speed, rest: self.rest, lands: self.lands, points: &points };
        let Movement::Walk(walk) = &entity.movement;
        let seconds = (now.to_micros_since_unix_epoch() - self.started.to_micros_since_unix_epoch()) as f64 / 1e6;
        movement::sample(&route, walk, physics, seconds)
    }

    /// Where its route ends.
    pub fn end(&self) -> [f64; 3] {
        self.points.last().map_or([0.0; 3], |point| [point.x, point.y, point.z])
    }
}

fn point([x, y, z]: [f64; 3]) -> RoutePoint {
    RoutePoint { x, y, z }
}

/// A player, as the creature brain names them.
pub fn player_id(identity: Identity) -> PlayerId {
    PlayerId(identity.to_byte_array())
}

pub fn identity_of(player: PlayerId) -> Identity {
    Identity::from_byte_array(player.0)
}
