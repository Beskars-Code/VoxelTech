//! Where a creature is on the route the server gave it (`movement::sample`),
//! so the game moves it exactly where the server thinks it is.

use content::Movement;
use movement::{Gait, Route};

use crate::gameplay::{VtGameplay, entity};
use crate::{VtText, text};

/// A creature's route, from the server's `creature_route` row.
#[repr(C)]
pub struct VtRoute {
    /// 0 walking, 1 hopping, 2 flying.
    gait: u32,
    speed: f64,
    rest: f64,
    lands: bool,
    /// `point_count` feet points, x, y and z each.
    points: *const [f64; 3],
    point_count: u32,
}

#[repr(C)]
pub struct VtRouteSample {
    position: [f64; 3],
    velocity: [f64; 3],
    on_ground: bool,
    flying: bool,
    arrived: bool,
}

/// Where creature `entity_index` is `seconds` after it set off on `route`, in a world of type `world_type` (its
/// gravity; the home world's when unknown).
///
/// # Safety
/// `gameplay` must be live, `entity_index` in range, `world_type` live UTF-8 bytes of its length, and `route` point at
/// `point_count` points.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_route_sample(gameplay: *const VtGameplay, world_type: VtText, entity_index: u32, route: *const VtRoute, seconds: f64) -> VtRouteSample {
    let gameplay = unsafe { &*gameplay };
    let content = &gameplay.content;
    let physics = &content.world_type(&unsafe { text(&world_type) }).unwrap_or_else(|| content.home_world_type()).physics;
    let Movement::Walk(walk) = &entity(gameplay, entity_index).movement;
    let route = unsafe { &*route };
    let points = if route.points.is_null() { &[][..] } else { unsafe { std::slice::from_raw_parts(route.points, route.point_count as usize) } };
    let gait = match route.gait {
        1 => Gait::Hop,
        2 => Gait::Fly,
        _ => Gait::Walk,
    };
    let sample = movement::sample(&Route { gait, speed: route.speed, rest: route.rest, lands: route.lands, points }, walk, physics, seconds);
    VtRouteSample { position: sample.position, velocity: sample.velocity, on_ground: sample.on_ground, flying: sample.flying, arrived: sample.arrived }
}
