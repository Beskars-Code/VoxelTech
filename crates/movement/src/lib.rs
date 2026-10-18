//! How creatures move: one fixed step at a time, a box hitbox against the
//! block grid. A step is a pure function of the creature's body and movement
//! (its entity file), the world's physics (its world file), its motion, the
//! input and the blocks around it. It uses only basic arithmetic, so the game
//! and the server compute the same result. Positions and speeds are in blocks
//! (and blocks per second), with `x` east, `y` up and `z` south.

mod collide;
mod route;
mod walk;

use content::{Body, Movement, Physics};

pub use route::{Gait, Route, Sample, duration, sample};

/// The length of one step: the game runs 60 steps per second.
pub const STEP_SECONDS: f64 = 1.0 / 60.0;

/// The blocks a creature can bump into.
pub trait Blocks {
    /// Whether the block at this position stops movement. Air and liquids do not.
    fn is_solid(&self, block: [i32; 3]) -> bool;
}

/// Where a creature is and how it is moving.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Motion {
    /// The point between its feet.
    pub position: [f64; 3],
    pub velocity: [f64; 3],
    /// Whether it stood on something at the end of the last step.
    pub on_ground: bool,
}

/// What the creature wants to do this step.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Input {
    /// The direction to move in, along x and z. Longer than 1 counts as 1.
    pub direction: [f64; 2],
    pub jump: bool,
    /// Run instead of walk on the ground, at the creature's run speed (its walk speed when it has none).
    pub sprint: bool,
    /// Fly instead of walk: no gravity, `rise` moves up and down. Only for creatures with a fly speed.
    pub fly: bool,
    /// While flying: 1 to rise, -1 to sink, 0 to hover.
    pub rise: f64,
    /// Multiplies the speed of walking, running and flying (across, up and down): 1 is
    /// normal (`/speed`, speed items). Jumping and falling keep theirs.
    pub speed: f64,
}

/// Moves the creature by one step of `STEP_SECONDS`.
pub fn step(body: &Body, movement: &Movement, physics: &Physics, motion: Motion, input: Input, blocks: &impl Blocks) -> Motion {
    match movement {
        Movement::Walk(walk) => walk::step(body, walk, physics, motion, input, blocks),
    }
}
