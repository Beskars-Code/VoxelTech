use std::collections::BTreeMap;

use serde::Deserialize;

use super::stat::Stat;
use crate::content_id::ContentId;

/// A kind of creature: the player, an animal, a monster.
pub struct EntityType {
    pub id: ContentId,
    pub name: String,
    /// Players are this creature. Loading fails unless exactly one entity type is marked.
    pub player: bool,
    pub body: Body,
    pub movement: Movement,
    pub appearance: Appearance,
    pub equipment: Equipment,
    /// The parts of its model, in file order.
    pub parts: Vec<Part>,
    /// The values the server keeps for each creature of this type, such as health.
    pub stats: Vec<Stat>,
}

impl EntityType {
    /// Every wearable slot in paint order: appearance first, then equipment.
    /// A later slot paints over an earlier one.
    pub fn slots(&self) -> impl Iterator<Item = &String> {
        self.appearance.slots.iter().chain(&self.equipment.slots)
    }

    /// Why a slot name is unknown, listing the real ones; `None` when it is a slot.
    pub(crate) fn unknown_slot(&self, slot: &str) -> Option<String> {
        if self.slots().any(|known| known == slot) {
            return None;
        }
        let slots: Vec<&str> = self.slots().map(String::as_str).collect();
        Some(format!("'{}' has no slot '{slot}', its slots are: {}", self.id, slots.join(", ")))
    }
}

/// What the creature itself looks like (skin, face, hair, underwear). These
/// slots are always drawn, under whatever it wears.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Appearance {
    pub slots: Vec<String>,
    /// The wearable each slot starts with.
    pub default: Look,
}

/// What the creature wears: each slot holds one item whose wearable is made
/// for that slot (a shirt, armor).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Equipment {
    pub slots: Vec<String>,
    /// Items a new creature starts wearing, each in its wearable's slot.
    #[serde(default)]
    pub starting: Vec<ContentId>,
}

/// The hitbox: a box with a square footprint, in blocks. It does not turn
/// with the creature, so it never catches on block corners.
#[derive(Clone, Copy, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Body {
    pub width: f32,
    pub height: f32,
    /// Height of the eyes above the feet, where a player's camera sits.
    pub eye_height: f32,
}

/// How a creature moves. A new way to move (flying, swimming) is a new
/// variant here plus its step in the movement crate.
#[derive(Clone, Copy, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Movement {
    Walk(Walk),
}

/// Walking on the ground, jumping, and falling with the world's gravity.
#[derive(Clone, Copy, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Walk {
    /// Blocks per second.
    pub speed: f32,
    /// Upward speed at the start of a jump, in blocks per second. How high
    /// that goes depends on the world's gravity.
    pub jump_speed: f32,
    /// Blocks per second when flying, for creatures that can fly (the player in creative). None: it never flies.
    #[serde(default)]
    pub fly_speed: Option<f32>,
}

/// One box of the model, such as a head or a leg. Positions are in voxels
/// (1/31 of a block) from the point between the feet: `x` toward the front,
/// `y` up, `z` toward the creature's right.
pub struct Part {
    pub name: String,
    /// Voxels along x, y and z.
    pub size: [usize; 3],
    /// The part's corner with the lowest x, y and z.
    pub at: [i32; 3],
    /// The joint the part turns around.
    pub pivot: [f32; 3],
    pub animation: Option<Animation>,
}

/// How a part moves on its joint. A new kind of motion (a wing flap) is a
/// new variant here plus its code in the game.
#[derive(Clone, Copy, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Animation {
    /// Tilts up and down with where the creature looks.
    Look,
    /// Swings forward and back while walking.
    Swing(Swing),
}

#[derive(Clone, Copy, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Swing {
    /// The largest angle from hanging straight, in degrees.
    pub angle: f32,
    /// Where in the stride the part starts, from 0 to 1. Limbs that move
    /// opposite each other differ by 0.5.
    pub phase: f32,
}

/// The wearable chosen for each slot. A slot left out stays bare.
pub type Look = BTreeMap<String, ContentId>;
