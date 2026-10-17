//! Creatures in the worlds (pigs, cows, frogs): which kind, where each stands,
//! which way it faces and how it looks. They come from spawn eggs (items with
//! `spawns`) used in creative mode. They do not move yet; the game draws and
//! animates them from these rows.

use content::EntityType;
use spacetimedb::{ReducerContext, Table};

use crate::definitions::content;
use crate::items::{hotbar_item, require_creative};
use crate::players::location_of;
use crate::world::standing_cell;

/// At most this many creatures share a world, so a held button cannot fill it.
const MOST_PER_WORLD: usize = 1000;

#[spacetimedb::table(accessor = creature, public)]
pub struct Creature {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub world_id: u32,
    /// Its creature type's ID, such as `voxeltech:pig`.
    pub entity: String,
    /// The point between its feet, in blocks: x east, y up, z south.
    pub x: f64,
    pub y: f64,
    pub z: f64,
    /// Degrees it faces, from east toward south.
    pub yaw: f32,
    /// Its own number: its animation's rhythm and the colors its wearables vary.
    pub seed: u32,
    /// The wearable it shows in each appearance slot (one variant each), in slot order.
    pub look: Vec<String>,
}

/// Puts the creature the item in one of the caller's hotbar slots spawns (a
/// spawn egg) in the cell at (x, y, z), standing on the block below it and
/// facing the caller, in a look picked at random among its variants. Creative
/// mode only; the egg is not used up.
#[spacetimedb::reducer]
pub fn spawn_creature(ctx: &ReducerContext, x: i64, y: i64, z: i64, hotbar_slot: u32) -> Result<(), String> {
    require_creative(ctx)?;
    let item = hotbar_item(ctx, ctx.sender(), hotbar_slot)?;
    let spawns = content().item(&item).and_then(|item| item.spawns.clone()).ok_or_else(|| format!("{item} does not spawn a creature"))?;
    let entity = content().entity(spawns.as_str()).ok_or_else(|| format!("there is no creature {spawns}"))?;
    let at = [x, y, z];
    let world_id = standing_cell(ctx, at)?;
    if ctx.db.creature().world_id().filter(world_id).count() >= MOST_PER_WORLD {
        return Err(format!("this world already holds {MOST_PER_WORLD} creatures"));
    }
    let feet = [x as f64 + 0.5, y as f64, z as f64 + 0.5];
    let caller = location_of(ctx, ctx.sender()).ok_or("the server does not know where you are yet")?;
    let yaw = (caller.z - feet[2]).atan2(caller.x - feet[0]).to_degrees() as f32;
    let look = random_look(ctx, entity);
    let seed = ctx.random::<u32>();
    ctx.db.creature().insert(Creature { id: 0, world_id, entity: spawns.to_string(), x: feet[0], y: feet[1], z: feet[2], yaw, seed, look });
    Ok(())
}

/// Removes every creature in a world; returns how many there were.
pub fn clear_creatures(ctx: &ReducerContext, world_id: u32) -> usize {
    let ids: Vec<u64> = ctx.db.creature().world_id().filter(world_id).map(|creature| creature.id).collect();
    for &id in &ids {
        ctx.db.creature().id().delete(id);
    }
    ids.len()
}

/// How many creatures a world holds.
pub fn count_creatures(ctx: &ReducerContext, world_id: u32) -> usize {
    ctx.db.creature().world_id().filter(world_id).count()
}

/// One wearable for each appearance slot its default look fills, picked at
/// random among the wearables made for that slot of this creature (its
/// variants). Slots the default leaves empty (a dog's collar) stay empty.
fn random_look(ctx: &ReducerContext, entity: &EntityType) -> Vec<String> {
    let mut look = Vec::new();
    for slot in entity.appearance.slots.iter().filter(|slot| entity.appearance.default.contains_key(*slot)) {
        let variants: Vec<&str> = content()
            .wearables()
            .filter(|wearable| wearable.entity == entity.id && &wearable.slot == slot)
            .map(|wearable| wearable.id.as_str())
            .collect();
        let picked = match variants.len() {
            0 => entity.appearance.default.get(slot).map(|id| id.as_str()),
            count => Some(variants[(ctx.random::<u32>() as usize) % count]),
        };
        look.extend(picked.map(str::to_string));
    }
    look
}
