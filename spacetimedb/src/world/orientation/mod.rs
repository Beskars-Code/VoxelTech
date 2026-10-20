//! Owner-only repair of generated log axes. Terrain and player edits stay untouched.

use spacetimedb::{ReducerContext, SpacetimeType};

use super::facing::Facing;
use super::new_map::check_generated_for;
use super::{section, world};
use crate::server_owner::require_owner;

#[derive(SpacetimeType)]
pub struct GeneratedOrientation {
    pub chunk_x: i32,
    pub chunk_z: i32,
    pub level: u8,
    pub cells: Vec<OrientedCell>,
}

#[derive(SpacetimeType)]
pub struct OrientedCell {
    pub cell: u16,
    pub number: u16,
    pub facing: Facing,
}

#[spacetimedb::reducer]
pub fn orient_generated(ctx: &ReducerContext, world_id: u32, seed: u64, patches: Vec<GeneratedOrientation>, check_only: bool) -> Result<(), String> {
    require_owner(ctx)?;
    if patches.len() > 256 || patches.iter().map(|patch| patch.cells.len()).sum::<usize>() > 32768 {
        return Err("an orientation batch has at most 256 sections and 32768 cells".into());
    }
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    check_generated_for(ctx, &world, seed)?;
    let mut totals = section::OrientationChanges::default();
    for patch in patches { totals.add(section::orient_generated(ctx, world_id, patch, check_only)?); }
    log::info!("Generated orientation: check_only={check_only} changed={} matched={} different={} absent={}", totals.changed, totals.matched, totals.different, totals.absent);
    Ok(())
}
