//! Players hitting creatures (left click): the creature loses health, flashes
//! and is knocked back, then runs or fights back as its temperament says; at
//! no health left it tips over and goes.

use behavior::Creature;
use spacetimedb::ReducerContext;

use super::mind::creature_mind;
use super::route::{CreatureRoute, creature_route, player_id};
use super::senses::{Palette, WorldSenses};
use super::think::{apply, living};
use super::creature;
use crate::definitions::content;
use crate::items::held_tool;
use crate::players::location_of;
use crate::sky::utc;
use crate::world::world_type_of;

/// Health a bare hand (or an item that is not a tool) takes per hit; a tool takes its own `damage`, never less.
const FIST_DAMAGE: f32 = 5.0;
/// How far from a player's eyes a creature's hitbox may be to hit it, in blocks: a little past the
/// game's reach, for the time the click takes to arrive.
const REACH: f64 = 5.5;
/// How long a dead creature lies tipped over before it goes, in seconds.
const DYING: f64 = 1.5;

/// The caller hits creature `creature_id` with what is in hotbar slot `hotbar_slot`: a tool hits with its damage
/// and wears by one use per hit that lands (in survival), anything else hits as a bare hand.
#[spacetimedb::reducer]
pub fn attack_creature(ctx: &ReducerContext, creature_id: u64, hotbar_slot: u32) -> Result<(), String> {
    let location = location_of(ctx, ctx.sender()).ok_or("the server does not know where you are yet")?;
    let creature = ctx.db.creature().id().find(creature_id).ok_or("that creature is gone")?;
    let route = ctx.db.creature_route().creature_id().find(creature_id).ok_or("that creature is gone")?;
    let row = ctx.db.creature_mind().creature_id().find(creature_id).ok_or("that creature cannot be hurt")?;
    if creature.world_id != location.world_id {
        return Err("that creature is in another world".to_string());
    }
    if route.dying {
        return Ok(());
    }
    let (entity, life) = living(&creature.entity).ok_or("that creature cannot be hurt")?;
    let world_type = world_type_of(ctx, creature.world_id)?;
    let now = ctx.timestamp;
    let at = route.sample(entity, &world_type.physics, now);
    let eyes = [location.x, location.y + f64::from(content().player_entity().body.eye_height), location.z];
    if gap_to(entity, at.position, eyes) > REACH {
        return Err("that creature is out of reach".to_string());
    }
    let palette = Palette::new(ctx);
    let senses = WorldSenses::new(ctx, creature.world_id, &palette);
    let middle = [at.position[0], at.position[1] + f64::from(entity.body.height) / 2.0, at.position[2]];
    if !open_between(&senses, eyes, middle) {
        return Err("something is in the way".to_string());
    }
    let attacker = behavior::Senses::players(&senses).iter().find(|player| player.id == player_id(ctx.sender())).copied().ok_or("you are not in this world")?;
    let brain = Creature { entity, life, physics: &world_type.physics, home: [creature.x, creature.y, creature.z], at, heading_to: route.end(), yaw: route.yaw, watching: route.watching.map(player_id) };
    let mut mind = row.mind();
    let tool = held_tool(ctx, ctx.sender(), hotbar_slot)?;
    let damage = tool.as_ref().map_or(FIST_DAMAGE, |held| held.tool.damage.max(FIST_DAMAGE));
    let Some(hurt) = behavior::hurt(&senses, &brain, &mut mind, &attacker, damage, utc(now)) else { return Ok(()) };
    if let Some(tool) = tool {
        tool.use_once(ctx);
    }
    let route = CreatureRoute { hurts: route.hurts.wrapping_add(1), dying: hurt.died, ..route };
    if hurt.died {
        mind.goal = "dying".to_string();
        let route = match &hurt.thought.plan {
            Some(plan) => route.follow(plan, now),
            None => route,
        };
        ctx.db.creature_route().creature_id().update(route);
        ctx.db.creature_mind().creature_id().update(row.with(&mind, now, DYING));
        return Ok(());
    }
    apply(ctx, row, route, &mind, hurt.thought, now, &mut Default::default());
    Ok(())
}

/// Whether nothing solid stands between two points (the player's eyes and the creature's middle).
fn open_between(senses: &WorldSenses, from: [f64; 3], to: [f64; 3]) -> bool {
    let offset = [to[0] - from[0], to[1] - from[1], to[2] - from[2]];
    let length = (offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]).sqrt();
    let steps = (length * 4.0).ceil().max(1.0) as usize;
    (1..steps).all(|step| {
        let share = step as f64 / steps as f64;
        let at = [0, 1, 2].map(|axis| (from[axis] + offset[axis] * share).floor() as i32);
        behavior::Senses::block(senses, at) != behavior::Block::Solid
    })
}

/// How far `eyes` are from the creature's hitbox (feet at `feet`), in blocks; 0 inside it.
fn gap_to(entity: &content::EntityType, feet: [f64; 3], eyes: [f64; 3]) -> f64 {
    let half = f64::from(entity.body.width) / 2.0;
    let low = [feet[0] - half, feet[1], feet[2] - half];
    let high = [feet[0] + half, feet[1] + f64::from(entity.body.height), feet[2] + half];
    let gap: Vec<f64> = (0..3).map(|axis| (low[axis] - eyes[axis]).max(eyes[axis] - high[axis]).max(0.0)).collect();
    (gap[0] * gap[0] + gap[1] * gap[1] + gap[2] * gap[2]).sqrt()
}
