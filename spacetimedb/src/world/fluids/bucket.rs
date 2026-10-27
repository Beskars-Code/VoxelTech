//! Buckets: a full one pours a source of its fluid where it is used, an empty one takes up a source.
//! In survival the bucket changes in the inventory (a water bucket becomes a bucket, and back); in
//! creative it stays as it is.

use content::{FluidState, HeldFluid};
use spacetimedb::ReducerContext;

use super::queue::wake_around;
use crate::block_palette::number_of;
use crate::definitions::content;
use crate::items::{hotbar_item, swap_one_in_hotbar};
use crate::players::{GameMode, abilities_of};
use crate::world::edit::{block_of, check_cell, within_reach};
use crate::world::hanging::break_hanging;
use crate::world::section::{Cell, block_at, set_block};
use crate::world::world_type_of;
use crate::world_items;

/// Uses the bucket in one of the caller's hotbar slots on the cell at (x, y, z): a full bucket pours
/// its fluid there (the cell beside the block aimed at), an empty one takes up the source there (the
/// fluid aimed at). The fluid around then flows.
#[spacetimedb::reducer]
pub fn use_bucket(ctx: &ReducerContext, x: i64, y: i64, z: i64, hotbar_slot: u32) -> Result<(), String> {
    let at = [x, y, z];
    let location = within_reach(ctx, at)?;
    let world_id = location.world_id;
    let item = hotbar_item(ctx, ctx.sender(), hotbar_slot)?;
    let held = content().item(&item).ok_or_else(|| format!("there is no item {item}"))?;
    let (becomes, mut changed) = match &held.fluid {
        Some(fluid) => (fluid.empty.as_str(), pour(ctx, world_id, at, fluid)?),
        None if content().holds_fluids(&item) => (fill(ctx, world_id, at, &item)?, Vec::new()),
        None => return Err(format!("{} is not a bucket", held.name)),
    };
    // With no room for it, the other bucket drops at the player's feet.
    let survival = abilities_of(ctx, ctx.sender()).game_mode == GameMode::Survival;
    if survival && swap_one_in_hotbar(ctx, ctx.sender(), hotbar_slot, becomes)? > 0 {
        world_items::spawn(ctx, world_id, [location.x, location.y, location.z], becomes, 1, 0, None);
    }
    changed.push(at);
    wake_around(ctx, world_id, &changed);
    Ok(())
}

/// Pours a source where there is room for one: air, flowing fluid, or a lone plant that gives way
/// (grass, a flower), which the fluid washes away with what hung on it. Returns the other cells it emptied.
fn pour(ctx: &ReducerContext, world_id: u32, at: [i64; 3], held: &HeldFluid) -> Result<Vec<[i64; 3]>, String> {
    check_cell(ctx, world_type_of(ctx, world_id)?, world_id, at, false)?;
    let fluid = content().block(held.fluid.as_str()).expect("items name fluids, checked at load");
    let room = block_of(ctx, block_at(ctx, world_id, at)).is_none_or(|(variant, block)| match variant.fluid {
        Some(state) => state != FluidState::Source,
        None => block.gives_way() && block.footprint.parts() == 1,
    });
    if !room {
        return Err(format!("there is no room for {} there", fluid.name));
    }
    let source = fluid.fluid_variant(FluidState::Source).expect("every fluid has a source");
    let number = number_of(ctx, source.id.as_str()).ok_or_else(|| format!("{} has no palette number yet", source.id))?;
    set_block(ctx, world_id, at, Cell { number, facing: content::Facing::Up, part: 0 });
    Ok(break_hanging(ctx, world_id, vec![at], false))
}

/// Takes up the source at `at` into the empty container `empty`, giving the full container's item.
fn fill(ctx: &ReducerContext, world_id: u32, at: [i64; 3], empty: &str) -> Result<&'static str, String> {
    let (variant, fluid) = block_of(ctx, block_at(ctx, world_id, at)).filter(|(_, block)| block.liquid()).ok_or("there is no fluid there")?;
    if variant.fluid != Some(FluidState::Source) {
        return Err(format!("only still {} fills a bucket, not flowing", fluid.name));
    }
    let full = content().filled_with(empty, fluid.id.as_str()).ok_or_else(|| format!("{empty} does not hold {}", fluid.name))?;
    set_block(ctx, world_id, at, Cell::AIR);
    Ok(full.id.as_str())
}
