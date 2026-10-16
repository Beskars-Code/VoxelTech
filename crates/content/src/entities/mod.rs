//! Creatures: the player, animals, monsters. An entity type is a body (its
//! hitbox), a way of moving, and a model made of parts with joints and
//! animations. What it looks like comes from wearables, one per slot, painted
//! in slot order onto the parts: its skin, face and hair, then what it wears
//! (clothes, armor). A new creature is one entity file; a new skin, haircut,
//! shirt or armor piece is one wearable file.

mod entity_file;
mod entity_type;
mod look;
mod stat;
mod wearable;

pub(crate) use entity_file::parse_entity;
pub use entity_type::{Animation, Appearance, Body, EntityType, Equipment, Look, Movement, Part, Swing, Walk};
pub(crate) use look::{bake_look, check_entity_defaults, check_look};
pub use stat::Stat;
pub use wearable::Wearable;
pub(crate) use wearable::parse_wearable;
