//! Walking: steering on the ground and a little in the air, jumping, and
//! falling with the world's gravity and air drag. Creatures with a fly speed
//! can also fly: no gravity, rising and sinking on demand.

use content::{Body, Physics, Walk};

use crate::collide::{Hitbox, slide};
use crate::{Blocks, Input, Motion, STEP_SECONDS};

/// How quickly the walking speed follows the input, per second: snappy on
/// the ground, slight steering in the air.
const GROUND_GRIP: f64 = 20.0;
const AIR_GRIP: f64 = 3.0;
/// Flying steers firmly, so stopping in the air is quick.
const FLY_GRIP: f64 = 10.0;
/// Rising and sinking go at this share of the fly speed.
const FLY_RISE_SHARE: f64 = 0.6;

pub(crate) fn step(body: &Body, walk: &Walk, physics: &Physics, motion: Motion, input: Input, blocks: &impl Blocks) -> Motion {
    let velocity = match walk.fly_speed {
        Some(fly_speed) if input.fly => fly_velocity(f64::from(fly_speed), motion, input),
        _ => walk_velocity(walk, physics, motion, input),
    };
    slide_by(body, motion, velocity, blocks)
}

fn walk_velocity(walk: &Walk, physics: &Physics, motion: Motion, input: Input) -> [f64; 3] {
    let mut velocity = motion.velocity;
    let target = clamp_length(input.direction).map(|part| part * f64::from(walk.ground_speed(input.sprint)) * input.speed);
    let grip = if motion.on_ground { GROUND_GRIP } else { AIR_GRIP };
    let blend = (grip * STEP_SECONDS).min(1.0);
    velocity[0] += (target[0] - velocity[0]) * blend;
    velocity[2] += (target[1] - velocity[2]) * blend;
    if motion.on_ground && input.jump {
        velocity[1] = f64::from(walk.jump_speed);
    }
    velocity[1] -= f64::from(physics.gravity) * STEP_SECONDS;
    velocity[1] -= velocity[1] * f64::from(physics.air_drag) * STEP_SECONDS;
    velocity
}

fn fly_velocity(fly_speed: f64, motion: Motion, input: Input) -> [f64; 3] {
    let [x, z] = clamp_length(input.direction).map(|part| part * fly_speed * input.speed);
    let y = input.rise.clamp(-1.0, 1.0) * fly_speed * FLY_RISE_SHARE * input.speed;
    let blend = (FLY_GRIP * STEP_SECONDS).min(1.0);
    let mut velocity = motion.velocity;
    for (axis, target) in [(0, x), (1, y), (2, z)] {
        velocity[axis] += (target - velocity[axis]) * blend;
    }
    velocity
}

/// Moves the hitbox by one step of `velocity`, stopping at blocks.
fn slide_by(body: &Body, motion: Motion, mut velocity: [f64; 3], blocks: &impl Blocks) -> Motion {
    let offset = velocity.map(|speed| speed * STEP_SECONDS);
    let (moved, blocked) = slide(hitbox(body, motion.position), offset, blocks);
    for axis in 0..3 {
        if blocked[axis] {
            velocity[axis] = 0.0;
        }
    }
    Motion { position: feet(&moved), velocity, on_ground: blocked[1] && offset[1] < 0.0 }
}

/// The input direction, shortened to length 1 when longer.
fn clamp_length([x, z]: [f64; 2]) -> [f64; 2] {
    let squared = x * x + z * z;
    if squared <= 1.0 {
        return [x, z];
    }
    let length = squared.sqrt();
    [x / length, z / length]
}

fn hitbox(body: &Body, [x, y, z]: [f64; 3]) -> Hitbox {
    let half = f64::from(body.width) / 2.0;
    Hitbox { low: [x - half, y, z - half], high: [x + half, y + f64::from(body.height), z + half] }
}

fn feet(hitbox: &Hitbox) -> [f64; 3] {
    [(hitbox.low[0] + hitbox.high[0]) / 2.0, hitbox.low[1], (hitbox.low[2] + hitbox.high[2]) / 2.0]
}
