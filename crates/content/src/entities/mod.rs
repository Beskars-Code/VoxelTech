//! Creatures: the player, animals, monsters. An entity type is a body (its
//! hitbox), a way of moving, a model made of parts with joints (each riding on
//! a parent, a limb bent in two), and the animation that moves them
//! (`crate::animations`). What it looks like comes from wearables, one per slot, painted
//! in slot order onto the parts: its skin, face and hair, then what it wears
//! (clothes, armor). A new creature is one entity file; a new skin, haircut,
//! shirt or armor piece is one wearable file.

mod entity_file;
mod entity_type;
mod life;
mod look;
mod stat;
mod wearable;

pub(crate) use entity_file::parse_entity;
pub use entity_type::{Appearance, Body, EntityType, Equipment, FILL_SCALE, Fill, Hops, Look, Movement, Part, Walk};
pub use life::{Attack, BlockSet, Category, FlyAround, Goal, Graze, Idle, Life, LookAround, Near, Perch, Sit, SpawnRule, SpawnTime, Temperament, Wander};
pub(crate) use life::resolve_life;
pub use look::Painted;
pub(crate) use look::{check_entity_defaults, check_look, paint_look, worn};
pub use stat::Stat;
pub use wearable::Wearable;
pub(crate) use wearable::parse_wearable;
