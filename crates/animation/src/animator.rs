//! One creature's animation state: what its formulas' inputs are, eased from
//! frame to frame, and which way its body faces.

use content::{EntityType, Inputs, Movement};

/// The head turns this far (degrees) from where the body faces before the body follows.
const FREE_TURN: f32 = 50.0;
/// Walking at an angle, the body turns at most this far toward where it walks; the legs step sideways for the rest.
const WALK_TURN: f32 = 20.0;
/// The head never turns further than this from the body, however fast the creature looks around.
const MOST_TURN: f32 = 75.0;
/// Walking at an angle further than this from where it looks, the creature walks backward.
const BACKWARD: f32 = 100.0;
/// Slower than this (blocks per second), the creature counts as standing.
const MOVING: f32 = 0.25;
/// How quickly each input eases toward what the creature does, per second.
const BODY_EASE: f64 = 8.0;
const WALK_EASE: f64 = 9.0;
const AIR_EASE: f64 = 12.0;
const RISE_EASE: f64 = 10.0;
const FLY_EASE: f64 = 4.0;
const ACTION_EASE: f64 = 7.0;
/// A landing fades out over this many seconds.
const LANDING_SECONDS: f64 = 0.4;
/// Shorter hops (seconds in the air) do not land with a dip.
const SHORTEST_FALL: f32 = 0.15;
/// One arm swing (breaking, placing, attacking) takes this long.
const SWING_SECONDS: f64 = 0.3;

/// What the game sees a creature doing this frame.
#[derive(Clone, Copy, Default)]
pub struct Observed {
    /// Blocks per second: x east, y up, z south.
    pub velocity: [f32; 3],
    pub on_ground: bool,
    pub flying: bool,
    /// Breaking, placing or attacking: its arm swings again and again while this holds.
    pub swinging: bool,
    /// Where it looks: degrees around from east (+x) toward south (+z), and up.
    pub look_yaw: f32,
    pub look_pitch: f32,
    /// What else it is doing: bit `n` set while it does `content::ACTIONS[n]` (crouching, eating, placing).
    pub actions: u32,
}

/// One frame of animation: the inputs for the creature's formulas, and the
/// way its body faces (degrees around from east toward south).
pub struct Step {
    pub inputs: Inputs,
    pub body_yaw: f32,
}

pub struct Animator {
    inputs: Inputs,
    /// None until the first step, which faces the body where the creature looks.
    body_yaw: Option<f32>,
    /// Seconds since it last stood on the ground or flew.
    in_air: f32,
    /// Its up or down speed the frame before, in blocks per second.
    last_rise: f32,
}

impl Animator {
    /// `seed` tells creatures apart, so a herd does not move in step.
    pub fn new(seed: u32) -> Self {
        let spread = seed.wrapping_mul(2_654_435_761) >> 8;
        let inputs = Inputs { seed: f64::from(spread) / f64::from(1u32 << 24), ..Inputs::default() };
        Self { inputs, body_yaw: None, in_air: 0.0, last_rise: 0.0 }
    }

    /// Moves the animation on by `seconds` of the creature doing `observed`.
    pub fn step(&mut self, entity: &EntityType, seconds: f32, observed: &Observed) -> Step {
        let dt = f64::from(seconds.max(0.0));
        let [x, y, z] = observed.velocity;
        let speed = x.hypot(z);
        let forward = self.turn_body(observed, speed, seconds);
        let body_yaw = self.body_yaw.expect("turned above");
        // Across the body, toward its right: the heading's sine from where the body faces.
        let across = if speed > MOVING { (z.atan2(x).to_degrees() - body_yaw).to_radians().sin() } else { 0.0 };
        let inputs = &mut self.inputs;
        inputs.time += dt;
        let Movement::Walk(walk) = entity.movement;
        if let Some(animation) = &entity.animation {
            // Legs step no faster than at the run speed: faster (`/speed`, speed items) they slide instead of blurring.
            let stepping = speed.min(walk.ground_speed(true));
            inputs.stride += f64::from(forward * stepping * seconds / animation.stride);
        }
        ease(&mut inputs.walk, f64::from((speed / walk.speed).min(1.0)), WALK_EASE, dt);
        ease(&mut inputs.side, f64::from(across), WALK_EASE, dt);
        let in_air = !observed.on_ground && !observed.flying;
        ease(&mut inputs.air, if in_air { 1.0 } else { 0.0 }, AIR_EASE, dt);
        ease(&mut inputs.fly, if observed.flying { 1.0 } else { 0.0 }, FLY_EASE, dt);
        ease(&mut inputs.rise, f64::from(y), RISE_EASE, dt);
        inputs.look_pitch = f64::from(observed.look_pitch.clamp(-80.0, 80.0));
        inputs.look_yaw = f64::from(wrap(observed.look_yaw - body_yaw));
        self.land(in_air, seconds);
        self.swing(observed.swinging, dt);
        for (bit, action) in self.inputs.actions.iter_mut().enumerate() {
            ease(action, f64::from((observed.actions >> bit) & 1), ACTION_EASE, dt);
        }
        self.last_rise = y;
        Step { inputs: self.inputs, body_yaw }
    }

    /// Turns the body a little toward where the creature walks (`WALK_TURN`), and
    /// standing, lets the head turn up to `FREE_TURN` on its own. Returns 1 walking
    /// forward, -1 backward.
    fn turn_body(&mut self, observed: &Observed, speed: f32, seconds: f32) -> f32 {
        let look = observed.look_yaw;
        let body = self.body_yaw.get_or_insert(look);
        let mut target = look + wrap(*body - look).clamp(-FREE_TURN, FREE_TURN);
        let mut forward = 1.0;
        if speed > MOVING {
            let heading = observed.velocity[2].atan2(observed.velocity[0]).to_degrees();
            let backward = wrap(heading - look).abs() > BACKWARD;
            let toward = if backward { heading + 180.0 } else { heading };
            forward = if backward { -1.0 } else { 1.0 };
            target = look + wrap(toward - look).clamp(-WALK_TURN, WALK_TURN);
        }
        let eased = *body + wrap(target - *body) * (1.0 - (-BODY_EASE * f64::from(seconds)).exp()) as f32;
        *body = wrap(look + wrap(eased - look).clamp(-MOST_TURN, MOST_TURN));
        forward
    }

    /// Lands with a dip after a fall, deeper the faster it fell, then fades it out.
    fn land(&mut self, in_air: bool, seconds: f32) {
        let inputs = &mut self.inputs;
        if in_air {
            self.in_air += seconds;
            return;
        }
        if self.in_air > SHORTEST_FALL {
            inputs.land = inputs.land.max(f64::from((0.2 - self.last_rise / 20.0).clamp(0.0, 1.0)));
        }
        self.in_air = 0.0;
        inputs.land = (inputs.land - f64::from(seconds) / LANDING_SECONDS).max(0.0);
    }

    /// Runs the arm swing from 0 to 1, over and over while swinging holds, finishing the last one after.
    fn swing(&mut self, swinging: bool, dt: f64) {
        let swing = &mut self.inputs.swing;
        if *swing == 0.0 && !swinging {
            return;
        }
        *swing += dt / SWING_SECONDS;
        if *swing >= 1.0 {
            *swing = if swinging { *swing - 1.0 } else { 0.0 };
        }
    }
}

/// Eases `value` toward `target` at `rate` per second, the same at any frame rate.
fn ease(value: &mut f64, target: f64, rate: f64, dt: f64) {
    *value += (target - *value) * (1.0 - (-rate * dt).exp());
}

/// The same angle within -180 to 180 degrees.
fn wrap(degrees: f32) -> f32 {
    (degrees + 180.0).rem_euclid(360.0) - 180.0
}
