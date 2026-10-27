//! Breaking and placing blocks. The game only asks: the server checks reach,
//! what is there, what holds it up, who is in the way and, in survival, what it
//! costs or gives. A block taking several cells (a tall torch) is placed and
//! broken whole (`footprint.rs`). An edited section is marked so world
//! generation never overwrites it.

use content::{BlockType, Variant, WorldType};
use spacetimedb::{Identity, ReducerContext};

use super::body::hitbox;
use super::breaking::{check_break, forget_breaking_at, stop_breaking};
use super::facing::{Facing, along};
use super::fluids::wake_around;
use super::footprint::{Whole, cells_of, put_whole, remove_whole, whole_at};
use super::hanging::break_hanging;
use super::section::{block_at, is_generated};
use super::world_type_of;
use crate::block_palette::{number_of, variant_of};
use crate::definitions::content;
use crate::items::{hotbar_item, take_one_from_hotbar};
use crate::machines::{block_placed, block_removed};
use crate::players::{GameMode, PlayerLocation, abilities_of, location_of, online_players};

/// How far from a player's eyes they can reach a block's center, in blocks.
/// The game aims at 5; the rest allows for its reported position lagging behind.
const REACH: f64 = 6.0;

/// Breaks the block one of whose cells is at (x, y, z): all its cells go. In survival the server decides with the
/// tool in hotbar slot `hotbar_slot` (`breaking.rs`): the break must not come too soon, what the block drops falls
/// where it was when the tool harvests it, and the tool wears. In creative it goes at once and drops nothing.
#[spacetimedb::reducer]
pub fn break_block(ctx: &ReducerContext, x: i64, y: i64, z: i64, hotbar_slot: u32) -> Result<(), String> {
    let at = [x, y, z];
    let world_id = within_reach(ctx, at)?.world_id;
    let whole = whole_at(ctx, world_id, at).ok_or("there is no block there")?;
    if whole.block.liquid() {
        return Err(format!("{} cannot be broken", whole.block.name));
    }
    let survival = abilities_of(ctx, ctx.sender()).game_mode == GameMode::Survival;
    let harvest = survival.then(|| check_break(ctx, world_id, &whole, hotbar_slot)).transpose()?;
    let gone = remove_block(ctx, world_id, &whole);
    stop_breaking(ctx);
    if let Some(harvest) = harvest {
        harvest.finish(ctx, world_id, &whole);
    }
    let broken = break_hanging(ctx, world_id, gone.clone(), survival);
    wake_around(ctx, world_id, &[gone, broken].concat());
    Ok(())
}

/// Places the block of the item in one of the caller's hotbar slots at (x, y, z), against the face pointing `face`
/// of the block next to it (up for its top). A block that hangs (a torch) then faces `face` and needs that
/// block solid; any other block needs a solid block on any side. A block taking several cells takes them from
/// there (a tall torch the cell above too), and every one must be free: air, water or a plant that gives way
/// (tall grass goes whole). Places nothing when it cannot go there.
#[spacetimedb::reducer]
pub fn place_block(ctx: &ReducerContext, x: i64, y: i64, z: i64, face: Facing, hotbar_slot: u32) -> Result<(), String> {
    let at = [x, y, z];
    let world_id = within_reach(ctx, at)?.world_id;
    let (block, number) = held_block(ctx, hotbar_slot)?;
    let facing = block.facing_against(face.into()).ok_or_else(|| format!("{} does not go there", block.name))?;
    check_support(ctx, world_id, at, block, facing)?;
    let world_type = world_type_of(ctx, world_id)?;
    let cells: Vec<[i64; 3]> = cells_of(block, at, facing).into_iter().map(|(_, cell)| cell).collect();
    for &cell in &cells {
        if is_taken(ctx, world_id, cell) {
            return Err(format!("there is no room for {} there", block.name));
        }
        check_cell(ctx, world_type, world_id, cell, !block.passable)?;
    }
    let survival = abilities_of(ctx, ctx.sender()).game_mode == GameMode::Survival;
    if survival {
        take_one_from_hotbar(ctx, ctx.sender(), hotbar_slot)?;
    }
    // What gives way (grass, tall grass) goes whole, so no half of a tall plant is left behind, and what stood on it
    // (sugar cane above the cane replaced) breaks unless the new block holds it.
    let gone = remove_overlapped(ctx, world_id, &cells);
    put_whole(ctx, world_id, at, number, block, facing);
    placed_here(ctx, world_id, at, number, &cells);
    let broken = break_hanging(ctx, world_id, gone.clone(), survival);
    wake_around(ctx, world_id, &[cells, gone, broken].concat());
    Ok(())
}

/// Sets a block to a variant facing `facing`, or to air with `None`, as an operator's
/// cheat: no reach, cost or support. A block taking several cells takes them from `at`,
/// and whatever held any of them goes whole. Refuses a facing the block cannot take, a
/// spot outside the world or on land not generated yet (an edited section there would keep
/// world generation out of its column for good), a variant without a palette number, and a
/// solid block where a player stands. Checks everything before writing. Blocks that hung on
/// the blocks there break when the new one is not solid.
pub fn put_block(ctx: &ReducerContext, world_id: u32, at: [i64; 3], variant: Option<&str>, facing: content::Facing) -> Result<(), String> {
    let placed = variant.map(|variant| placed_block(ctx, variant, facing)).transpose()?;
    let facing = placed.map_or(facing, |(_, _, facing)| facing);
    let cells: Vec<[i64; 3]> = match placed {
        Some((_, block, _)) => cells_of(block, at, facing).into_iter().map(|(_, cell)| cell).collect(),
        None => vec![at],
    };
    let world_type = world_type_of(ctx, world_id)?;
    let solid = placed.is_some_and(|(_, block, _)| !block.passable);
    cells.iter().try_for_each(|&cell| check_cell(ctx, world_type, world_id, cell, solid))?;
    let mut gone = remove_overlapped(ctx, world_id, &cells);
    if let Some((number, block, _)) = placed {
        put_whole(ctx, world_id, at, number, block, facing);
        placed_here(ctx, world_id, at, number, &cells);
    }
    gone.extend(cells);
    let broken = break_hanging(ctx, world_id, gone.clone(), false);
    wake_around(ctx, world_id, &[gone, broken].concat());
    Ok(())
}

/// Removes every block holding one of `cells`, whole, and gives where they were.
fn remove_overlapped(ctx: &ReducerContext, world_id: u32, cells: &[[i64; 3]]) -> Vec<[i64; 3]> {
    let wholes: Vec<_> = cells.iter().filter_map(|&cell| whole_at(ctx, world_id, cell)).collect();
    wholes.iter().flat_map(|whole| remove_block(ctx, world_id, whole)).collect()
}

/// Removes a placed block whole, and what it opens with it (its slots spill where it stood); gives the cells it
/// emptied. Every way a block is broken or replaced by a block goes through here (fluids only wash plants away).
/// Whoever was breaking it starts over on what comes next.
pub(super) fn remove_block(ctx: &ReducerContext, world_id: u32, whole: &Whole) -> Vec<[i64; 3]> {
    let gone = remove_whole(ctx, world_id, whole);
    let cells: Vec<[i64; 3]> = whole.cells().into_iter().map(|(_, cell)| cell).collect();
    forget_breaking_at(ctx, world_id, &cells);
    block_removed(ctx, world_id, whole.origin);
    gone
}

/// After a block of palette number `number` was placed at `at`, taking `cells`: nobody's earlier breaking there
/// counts, and the machines hear of it.
fn placed_here(ctx: &ReducerContext, world_id: u32, at: [i64; 3], number: u16, cells: &[[i64; 3]]) {
    forget_breaking_at(ctx, world_id, cells);
    let (variant, _) = block_of(ctx, number).expect("a variant just placed has a palette number");
    block_placed(ctx, world_id, at, variant);
}

/// The palette number and block type of a variant an operator sets facing `facing`, once it may face that way.
fn placed_block(ctx: &ReducerContext, variant: &str, facing: content::Facing) -> Result<(u16, &'static BlockType, content::Facing), String> {
    let number = number_of(ctx, variant).ok_or_else(|| format!("there is no block {variant}"))?;
    let (_, block) = block_of(ctx, number).ok_or_else(|| format!("there is no block {variant}"))?;
    let stored = block.facing_against(facing);
    if stored.is_none() || (block.rotation == content::BlockRotation::Fixed && stored != Some(facing)) {
        return Err(format!("{} does not face {}", block.name, facing.name()));
    }
    Ok((number, block, stored.expect("the block accepts this facing")))
}

/// The block type and palette number of the block item in one of the caller's hotbar slots.
fn held_block(ctx: &ReducerContext, hotbar_slot: u32) -> Result<(&'static BlockType, u16), String> {
    let item = hotbar_item(ctx, ctx.sender(), hotbar_slot)?;
    let variant = content().item(&item).and_then(|item| item.places.clone()).ok_or_else(|| format!("{item} is not a block"))?;
    let block = content().block_of(variant.as_str()).ok_or_else(|| format!("{variant} is not a block"))?;
    let number = number_of(ctx, variant.as_str()).ok_or_else(|| format!("{variant} has no palette number yet"))?;
    Ok((block, number))
}

/// A block that hangs needs a solid block behind it, against its facing (or one of its own kind below, when it
/// stacks), and standing, one its file lets it stand on (grass on fertile soil); any other block, a solid block on
/// any side.
fn check_support(ctx: &ReducerContext, world_id: u32, at: [i64; 3], block: &BlockType, facing: content::Facing) -> Result<(), String> {
    if !block.hangs() {
        let supported = content::Facing::ALL.into_iter().any(|side| is_solid(ctx, world_id, along(at, side, 1)));
        return if supported { Ok(()) } else { Err(format!("{} needs a solid block to go against", block.name)) };
    }
    let behind = along(at, facing, -1);
    if block.stacks() && is_same_block(ctx, world_id, behind, block) {
        return Ok(());
    }
    if !is_solid(ctx, world_id, behind) {
        return Err(format!("{} needs a solid block to go against", block.name));
    }
    let below = block_of(ctx, block_at(ctx, world_id, behind)).map(|(variant, _)| variant.id.as_str());
    if facing == content::Facing::Up && !below.is_some_and(|below| block.may_stand_on(below)) {
        return Err(format!("{} does not grow there", block.name));
    }
    Ok(())
}

/// Refuses a cell a block cannot be written to: outside the world, on land not generated yet (an edited section there
/// would keep world generation out of its column for good), or, for a `solid` block, where a player stands.
pub(super) fn check_cell(ctx: &ReducerContext, world_type: &WorldType, world_id: u32, at: [i64; 3], solid: bool) -> Result<(), String> {
    check_inside(world_type, at)?;
    if !is_generated(ctx, world_id, at) {
        return Err("that land is not generated yet".to_string());
    }
    if solid { check_room(ctx, world_id, at) } else { Ok(()) }
}

/// Refuses a solid block where a player stands.
fn check_room(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> Result<(), String> {
    match player_inside(ctx, world_id, at) {
        Some(player) if player == ctx.sender() => Err("you would be inside that block".to_string()),
        Some(_) => Err("someone would be inside that block".to_string()),
        None => Ok(()),
    }
}

/// Where a creature may stand: the cell at `at`, within the caller's reach, on generated land, free (not
/// solid) and on a solid block. Gives the caller's world.
pub fn standing_cell(ctx: &ReducerContext, at: [i64; 3]) -> Result<u32, String> {
    let world_id = within_reach(ctx, at)?.world_id;
    if !is_generated(ctx, world_id, at) {
        return Err("that land is not generated yet".to_string());
    }
    if is_solid(ctx, world_id, at) {
        return Err("there is no room there".to_string());
    }
    if !is_solid(ctx, world_id, along(at, content::Facing::Down, 1)) {
        return Err("it needs solid ground to stand on".to_string());
    }
    Ok(world_id)
}

/// Refuses a block at `at` in a world unless it is in the caller's world and within their reach, as for breaking it.
pub fn check_reach(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> Result<(), String> {
    if within_reach(ctx, at)?.world_id != world_id {
        return Err("that block is in another world".to_string());
    }
    Ok(())
}

/// The caller's location, when the block is inside their world and within their reach.
pub(super) fn within_reach(ctx: &ReducerContext, at: [i64; 3]) -> Result<PlayerLocation, String> {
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

/// Whether a block placed at `at` would replace one that should stay: a solid block, or one that hangs and is not
/// replaceable (a torch, so placing twice in a row never swaps it for another). Air, liquids and plants give way, whole.
fn is_taken(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> bool {
    block_of(ctx, block_at(ctx, world_id, at)).is_some_and(|(_, block)| !block.gives_way())
}

/// Whether the block at `at` is of the type `block`.
pub(super) fn is_same_block(ctx: &ReducerContext, world_id: u32, at: [i64; 3], block: &BlockType) -> bool {
    block_of(ctx, block_at(ctx, world_id, at)).is_some_and(|(_, found)| found.id == block.id)
}

/// Whether the block at `at` is solid: not air, a plant, a liquid or anything else a body passes through.
pub fn is_solid(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> bool {
    is_solid_number(ctx, block_at(ctx, world_id, at))
}

/// Whether a palette number is a solid block.
pub(super) fn is_solid_number(ctx: &ReducerContext, number: u16) -> bool {
    block_of(ctx, number).is_some_and(|(_, block)| !block.passable)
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
