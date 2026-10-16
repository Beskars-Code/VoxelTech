//! Breaking and placing blocks. The game only asks: the server checks reach,
//! what is there, who is in the way and, in survival, what it costs or gives.
//! An edited section is marked so world generation never overwrites it.

use content::{BlockType, Variant, WorldType};
use spacetimedb::{Identity, ReducerContext};

use super::body::hitbox;
use super::section::{block_at, is_generated, set_block};
use super::world_type_of;
use crate::block_palette::{number_of, variant_of};
use crate::definitions::content;
use crate::items::{give_items, hotbar_item, take_one_from_hotbar};
use crate::players::{GameMode, PlayerLocation, abilities_of, location_of, online_players};

/// How far from a player's eyes they can reach a block's center, in blocks.
/// The game aims at 5; the rest allows for its reported position lagging behind.
const REACH: f64 = 6.0;

/// The six neighbors of a block.
const NEIGHBORS: [[i64; 3]; 6] = [[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]];

#[spacetimedb::reducer]
pub fn break_block(ctx: &ReducerContext, x: i64, y: i64, z: i64) -> Result<(), String> {
    let at = [x, y, z];
    let location = within_reach(ctx, at)?;
    let number = block_at(ctx, location.world_id, at);
    let (variant, block) = block_of(ctx, number).ok_or("there is no block there")?;
    if block.liquid {
        return Err(format!("{} cannot be broken", block.name));
    }
    if abilities_of(ctx, ctx.sender()).game_mode == GameMode::Survival {
        if block.hardness.is_unbreakable() {
            return Err(format!("{} cannot be broken", block.name));
        }
        give_items(ctx, ctx.sender(), variant.id.as_str(), 1)?;
    }
    set_block(ctx, location.world_id, at, 0);
    Ok(())
}

/// Places the block of the item in one of the caller's hotbar slots.
#[spacetimedb::reducer]
pub fn place_block(ctx: &ReducerContext, x: i64, y: i64, z: i64, hotbar_slot: u32) -> Result<(), String> {
    let at = [x, y, z];
    let location = within_reach(ctx, at)?;
    let world_id = location.world_id;
    if block_of(ctx, block_at(ctx, world_id, at)).is_some_and(|(_, block)| !block.passable) {
        return Err("there is already a block there".to_string());
    }
    let supported = NEIGHBORS.iter().any(|step| is_solid(ctx, world_id, [x + step[0], y + step[1], z + step[2]]));
    if !supported {
        return Err("a block is placed against another block".to_string());
    }
    let item = hotbar_item(ctx, ctx.sender(), hotbar_slot)?;
    let variant = content().item(&item).and_then(|item| item.places.clone()).ok_or_else(|| format!("{item} is not a block"))?;
    let number = number_of(ctx, variant.as_str()).ok_or_else(|| format!("{variant} has no palette number yet"))?;
    if let Some(player) = player_inside(ctx, world_id, at) {
        let whom = if player == ctx.sender() { "you" } else { "someone" };
        return Err(format!("{whom} would be inside that block"));
    }
    if abilities_of(ctx, ctx.sender()).game_mode == GameMode::Survival {
        take_one_from_hotbar(ctx, ctx.sender(), hotbar_slot)?;
    }
    set_block(ctx, world_id, at, number);
    Ok(())
}

/// Sets a block to a variant, or to air with `None`, as an operator's cheat: no
/// reach, cost or support. Refuses a spot outside the world or on land not
/// generated yet (an edited section there would keep world generation out of
/// its column for good), a variant without a palette number, and a solid block
/// where a player stands. Checks everything before writing.
pub fn put_block(ctx: &ReducerContext, world_id: u32, at: [i64; 3], variant: Option<&str>) -> Result<(), String> {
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
    set_block(ctx, world_id, at, number);
    Ok(())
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
fn block_of(ctx: &ReducerContext, number: u16) -> Option<(&'static Variant, &'static BlockType)> {
    let id = variant_of(ctx, number)?;
    content().blocks().find_map(|block| block.variants.iter().find(|variant| variant.id.as_str() == id).map(|variant| (variant, block)))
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
