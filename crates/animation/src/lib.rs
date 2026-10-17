//! Creature animation for the game and blocktool's previews. An `Animator`
//! keeps one creature's animation going: each frame it takes what the game
//! sees the creature doing (`Observed`), eases that into the inputs its
//! animation file's formulas read, and turns its body toward where it walks or
//! looks. `pose` then places every part: each turned on its joint and riding
//! on its parent. Animation never changes the game: the server never runs it.

mod animator;
mod pose;

pub use animator::{Animator, Observed, Step};
pub use pose::{Placement, pose, turned};
