use std::collections::BTreeMap;

use serde::Deserialize;

use super::life::Life;
use super::stat::Stat;
use crate::animations::Animation;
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
    /// The parts of its model, in file order; a bent part is followed by the piece below its bend.
    pub parts: Vec<Part>,
    /// The boxes wearables paint: one per part in the file, a bent part's box holding both its pieces.
    pub(crate) paint_boxes: Vec<PaintBox>,
    /// How its parts move, from the animation file it names. None: it holds still.
    pub animation: Option<Animation>,
    /// The values the server keeps for each creature of this type, such as health.
    pub stats: Vec<Stat>,
    /// How it lives in the world on its own. None: it never moves by itself (the player).
    pub life: Option<Life>,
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
    /// Blocks per second when running (the player sprinting). None: it runs at `speed`.
    #[serde(default)]
    pub run_speed: Option<f32>,
    /// Blocks per second when flying, for creatures that can fly (the player in creative). None: it never flies.
    #[serde(default)]
    pub fly_speed: Option<f32>,
    /// It moves on the ground in hops instead of steps (frogs, rabbits). None: it walks.
    #[serde(default)]
    pub hops: Option<Hops>,
}

/// Moving on the ground in hops: each a jump at the creature's jump speed.
#[derive(Clone, Copy, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Hops {
    /// Blocks covered per hop, at most.
    pub length: f32,
    /// Seconds it rests on the ground before each hop.
    pub rest: f32,
}

impl Walk {
    /// Blocks per second on the ground, running or walking.
    pub fn ground_speed(&self, run: bool) -> f32 {
        self.run_speed.filter(|_| run).unwrap_or(self.speed)
    }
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
    /// The part it rides on, always listed before it: it moves with that part,
    /// then turns on its own joint. None: it rides on the creature itself.
    pub parent: Option<usize>,
    /// The paint box wearables paint it in (`EntityType::paint_boxes`), and the
    /// row of that box where its own voxels start.
    pub(crate) paint: usize,
    pub(crate) paint_row: usize,
    /// How many rows at its bottom and at its top narrow to a point, one voxel
    /// on every side per row: a bent limb's two pieces each reach into the other
    /// with a point, so a bent knee shows no gap (`Part::pointed`).
    pub(crate) points: [usize; 2],
}

impl Part {
    /// Whether voxel (x, y, z) of the part is cut away by its pointed ends: in a
    /// point's row `k` (counted from 1 at the row nearest the rest of the part),
    /// only voxels at least `k` from every side stay.
    pub(crate) fn pointed(&self, [x, y, z]: [usize; 3]) -> bool {
        let [width, height, depth] = self.size;
        let [below, above] = self.points;
        let row = if y < below { below - y } else if y + above >= height { y + above + 1 - height } else { return false };
        x < row || z < row || x + row >= width || z + row >= depth
    }
}

/// A box wearables paint, named like the part in the entity file: a part's
/// own, or a whole limb that a bend cuts into two parts.
pub(crate) struct PaintBox {
    pub(crate) name: String,
    pub(crate) size: [usize; 3],
}

/// The wearable chosen for each slot. A slot left out stays bare.
pub type Look = BTreeMap<String, ContentId>;
