//! Breaking and placing blocks. The game only asks: the server checks reach,
//! what is there, what holds it up, who is in the way and, in survival, what it
//! costs or gives. An edited section is marked so world generation never overwrites it.

use content::{BlockType, Variant, WorldType};
use spacetimedb::{Identity, ReducerContext};

use super::body::hitbox;
use super::facing::{Facing, along};
use super::hanging::break_hanging;
use super::section::{block_at, is_generated, set_block};
use super::world_type_of;
use crate::block_palette::{number_of, variant_of};
use crate::definitions::content;
use crate::items::{give_items, hotbar_item, take_one_from_hotbar};
use crate::players::{GameMode, PlayerLocation, abilities_of, location_of, online_players};

/// How far from a player's eyes they can reach a block's center, in blocks.
/// The game aims at 5; the rest allows for its reported position lagging behind.
const REACH: f64 = 6.0;

#[spacetimedb::reducer]
pub fn break_block(ctx: &ReducerContext, x: i64, y: i64, z: i64) -> Result<(), String> {
    let at = [x, y, z];
    let location = within_reach(ctx, at)?;
    let number = block_at(ctx, location.world_id, at);
    let (variant, block) = block_of(ctx, number).ok_or("there is no block there")?;
    if block.liquid {
        return Err(format!("{} cannot be broken", block.name));
    }
    let survival = abilities_of(ctx, ctx.sender()).game_mode == GameMode::Survival;
    if survival {
        if block.hardness.is_unbreakable() {
            return Err(format!("{} cannot be broken", block.name));
        }
        give_items(ctx, ctx.sender(), variant.id.as_str(), 1)?;
    }
    set_block(ctx, location.world_id, at, 0, content::Facing::Up);
    break_hanging(ctx, location.world_id, at, survival.then_some(ctx.sender()))
}

/// Places the block of the item in one of the caller's hotbar slots, against the face pointing `face` of
/// the block next to it (up for its top). A block that hangs (a torch) then faces `face` and needs that
/// block solid; any other block needs a solid block on any side. Places nothing when it cannot go there.
#[spacetimedb::reducer]
pub fn place_block(ctx: &ReducerContext, x: i64, y: i64, z: i64, face: Facing, hotbar_slot: u32) -> Result<(), String> {
    let at = [x, y, z];
    let world_id = within_reach(ctx, at)?.world_id;
    if is_taken(ctx, world_id, at) {
        return Err("there is already a block there".to_string());
    }
    let (block, number) = held_block(ctx, hotbar_slot)?;
    let facing = block.facing_against(face.into()).ok_or_else(|| format!("{} does not go there", block.name))?;
    check_support(ctx, world_id, at, block, facing)?;
    if !block.passable {
        check_room(ctx, world_id, at)?;
    }
    if abilities_of(ctx, ctx.sender()).game_mode == GameMode::Survival {
        take_one_from_hotbar(ctx, ctx.sender(), hotbar_slot)?;
    }
    set_block(ctx, world_id, at, number, facing);
    Ok(())
}

/// Sets a block to a variant facing `facing`, or to air with `None`, as an operator's
/// cheat: no reach, cost or support. Refuses a spot outside the world or on land not
/// generated yet (an edited section there would keep world generation out of
/// its column for good), a variant without a palette number, and a solid block
/// where a player stands. Checks everything before writing. Blocks that hung on
/// the block there break when the new one is not solid.
pub fn put_block(ctx: &ReducerContext, world_id: u32, at: [i64; 3], variant: Option<&str>, facing: content::Facing) -> Result<(), String> {
    check_inside(world_type_of(ctx, world_id)?, at)?;
    if !is_generated(ctx, world_id, at) {
        return Err("that land is not generated yet".to_string());
    }
    let number = match variant {
        Some(variant) => number_of(ctx, variant).ok_or_else(|| format!("there is no block {variant}"))?,
        None => 0,
    };
    let solid = block_of(ctx, number).is_some_and(|(_, block)| !block.passable);
    if solid && player_inside(ctx, world_id, at).is_some() {
        return Err("someone would be inside that block".to_string());
    }
    set_block(ctx, world_id, at, number, facing);
    break_hanging(ctx, world_id, at, None)
}

/// The block type and palette number of the block item in one of the caller's hotbar slots.
fn held_block(ctx: &ReducerContext, hotbar_slot: u32) -> Result<(&'static BlockType, u16), String> {
    let item = hotbar_item(ctx, ctx.sender(), hotbar_slot)?;
    let variant = content().item(&item).and_then(|item| item.places.clone()).ok_or_else(|| format!("{item} is not a block"))?;
    let block = content().block_of(variant.as_str()).ok_or_else(|| format!("{variant} is not a block"))?;
    let number = number_of(ctx, variant.as_str()).ok_or_else(|| format!("{variant} has no palette number yet"))?;
    Ok((block, number))
}

/// A block that hangs needs a solid block behind it, against its facing; any other block, a solid block on any side.
fn check_support(ctx: &ReducerContext, world_id: u32, at: [i64; 3], block: &BlockType, facing: content::Facing) -> Result<(), String> {
    let supported = if block.hangs() {
        is_solid(ctx, world_id, along(at, facing, -1))
    } else {
        content::Facing::ALL.into_iter().any(|side| is_solid(ctx, world_id, along(at, side, 1)))
    };
    if supported { Ok(()) } else { Err(format!("{} needs a solid block to go against", block.name)) }
}

/// Refuses a solid block where a player stands.
fn check_room(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> Result<(), String> {
    match player_inside(ctx, world_id, at) {
        Some(player) if player == ctx.sender() => Err("you would be inside that block".to_string()),
        Some(_) => Err("someone would be inside that block".to_string()),
        None => Ok(()),
    }
}

/// The caller's location, when the block is inside their world and within their reach.
fn within_reach(ctx: &ReducerContext, at: [i64; 3]) -> Result<PlayerLocation, String> {
    let location = location_of(ctx, ctx.sender()).ok_or("the server does not know where you are yet")?;
    check_inside(world_type_of(ctx, location.world_id)?, at)?;
    let eyes = [location.x, location.y + f64::from(content().player_entity().body.eye_height), location.z];
    let distance_squared: f64 = (0..3).map(|axis| (at[axis] as f64 + 0.5 - eyes[axis]).powi(2)).sum();
    if distance_squared > REACH * REACH {
        return Err("that block is out of reach".to_string());
    }
    Ok(location)
}

fn check_inside(world_type: &WorldType, [x, y, z]: [i64; 3]) -> Result<(), String> {
    let half = i64::from(world_type.size / 2);
    let inside = (-half..half).contains(&x) && (-half..half).contains(&z) && (0..i64::from(world_type.height)).contains(&y);
    if inside { Ok(()) } else { Err(format!("({x}, {y}, {z}) is outside {}", world_type.id)) }
}

/// The variant and block type of a palette number, or `None` for air (or a variant since removed).
pub(super) fn block_of(ctx: &ReducerContext, number: u16) -> Option<(&'static Variant, &'static BlockType)> {
    let id = variant_of(ctx, number)?;
    content().blocks().find_map(|block| block.variants.iter().find(|variant| variant.id.as_str() == id).map(|variant| (variant, block)))
}

/// Whether a block placed at `at` would replace one that should stay: a solid block, or one that hangs (a
/// torch, so placing twice in a row never swaps it for another). Air, liquids and other plants give way.
fn is_taken(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> bool {
    block_of(ctx, block_at(ctx, world_id, at)).is_some_and(|(_, block)| !block.passable || block.hangs())
}

pub(super) fn is_solid(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> bool {
    block_of(ctx, block_at(ctx, world_id, at)).is_some_and(|(_, block)| !block.passable)
}

/// An online player in this world whose hitbox the block would overlap.
fn player_inside(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> Option<Identity> {
    online_players(ctx).into_iter().find(|player| {
        location_of(ctx, *player).is_some_and(|location| {
            let (low, high) = hitbox([location.x, location.y, location.z]);
            location.world_id == world_id && (0..3).all(|axis| (at[axis] as f64) < high[axis] && (at[axis] + 1) as f64 > low[axis])
        })
    })
}
