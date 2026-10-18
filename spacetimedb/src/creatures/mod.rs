//! Creatures in the worlds (pigs, cows, frogs): which kind, where each was
//! born, its number and how it looks (`creature`), where it is going
//! (`creature_route`, public) and what it has in mind (`creature_mind`,
//! private: its health). They come from spawn eggs (items with `spawns`) used
//! in creative mode, and appear by themselves around players (`spawning`).
//! A timer lets them think (`think`): the decisions are `crates/behavior`'s,
//! which reads the world only through `senses`, so a separate trusted program
//! could take over the thinking later. Players hit them with `attack_creature`.

mod attack;
mod mind;
mod route;
mod senses;
mod spawning;
mod think;

use content::EntityType;
use spacetimedb::{ReducerContext, Table};

use crate::definitions::content;
use crate::items::{hotbar_item, require_creative};
use crate::players::location_of;
use crate::world::standing_cell;
use mind::{CreatureMind, creature_mind};
use route::{CreatureRoute, creature_route};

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
    /// Where it was born: the point between its feet, in blocks, x east, y up, z south. It wanders near it;
    /// where it is now is its `creature_route`.
    pub x: f64,
    pub y: f64,
    pub z: f64,
    /// Degrees it faced when born, from east toward south.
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
    think::keep_thinking(ctx);
    spawning::keep_spawning(ctx);
    let feet = [x as f64 + 0.5, y as f64, z as f64 + 0.5];
    let caller = location_of(ctx, ctx.sender()).ok_or("the server does not know where you are yet")?;
    let yaw = (caller.z - feet[2]).atan2(caller.x - feet[0]).to_degrees() as f32;
    add(ctx, world_id, entity, feet, yaw, false);
    Ok(())
}

/// Puts a new creature in a world, standing at `feet` facing `yaw`, in a look picked at random among its
/// variants; `natural` when it appeared by itself (it goes once no player is near). Returns its ID, or None
/// when the world is full.
fn add(ctx: &ReducerContext, world_id: u32, entity: &EntityType, feet: [f64; 3], yaw: f32, natural: bool) -> Option<u64> {
    if ctx.db.creature().world_id().filter(world_id).count() >= MOST_PER_WORLD {
        return None;
    }
    let look = random_look(ctx, entity);
    let seed = ctx.random::<u32>();
    let [x, y, z] = feet;
    let row = Creature { id: 0, world_id, entity: entity.id.to_string(), x, y, z, yaw, seed, look };
    let id = ctx.db.creature().insert(row).id;
    give_life(ctx, id, world_id, entity, feet, yaw, natural);
    Some(id)
}

/// A creature's route (standing at `feet`) and, when its kind lives by itself, its mind.
fn give_life(ctx: &ReducerContext, id: u64, world_id: u32, entity: &EntityType, feet: [f64; 3], yaw: f32, natural: bool) {
    let now = ctx.timestamp;
    ctx.db.creature_route().insert(CreatureRoute::standing(id, world_id, feet, yaw, now));
    if let Some(life) = &entity.life {
        ctx.db.creature_mind().insert(CreatureMind::new(id, world_id, life.health, natural, now));
    }
}

/// Removes a creature: its row, route and mind.
fn forget(ctx: &ReducerContext, id: u64) {
    ctx.db.creature().id().delete(id);
    ctx.db.creature_route().creature_id().delete(id);
    ctx.db.creature_mind().creature_id().delete(id);
}

/// Brings creatures up to date with this module version, and starts their timers: a creature from before
/// creatures moved gets a route and a mind. Safe to call any number of times.
pub fn sync_creatures(ctx: &ReducerContext) {
    let now = ctx.timestamp;
    for creature in ctx.db.creature().iter() {
        let Some(entity) = content().entity(&creature.entity) else {
            forget(ctx, creature.id);
            continue;
        };
        if ctx.db.creature_route().creature_id().find(creature.id).is_none() {
            give_life(ctx, creature.id, creature.world_id, entity, [creature.x, creature.y, creature.z], creature.yaw, false);
        } else if let Some(life) = &entity.life
            && ctx.db.creature_mind().creature_id().find(creature.id).is_none()
        {
            ctx.db.creature_mind().insert(CreatureMind::new(creature.id, creature.world_id, life.health, false, now));
        }
    }
    think::keep_thinking(ctx);
    spawning::keep_spawning(ctx);
}

/// Removes every creature in a world; returns how many there were.
pub fn clear_creatures(ctx: &ReducerContext, world_id: u32) -> usize {
    let ids: Vec<u64> = ctx.db.creature().world_id().filter(world_id).map(|creature| creature.id).collect();
    for &id in &ids {
        forget(ctx, id);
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
