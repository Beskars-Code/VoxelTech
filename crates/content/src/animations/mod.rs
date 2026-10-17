//! Animations: how creatures move, from `definitions/animations/`. An
//! animation is formulas per part (how far it turns and moves on its joint)
//! over inputs that say what the creature is doing (walking, falling, looking
//! around), grouped in layers whose weights blend them. A creature file names
//! the animation it plays; a new motion is a file edit, never code.

mod animation;
mod formula;
mod inputs;

pub use animation::{Animation, PartMotion};
pub(crate) use animation::{AnimationDefinition, parse_animation};
pub use inputs::{ACTIONS, Inputs};
