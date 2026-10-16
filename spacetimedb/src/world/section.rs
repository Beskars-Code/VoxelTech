//! Sections: the 15-cubes of blocks that worlds are stored, sent and drawn in.

use content::{SECTION_BLOCKS, WorldType};
use spacetimedb::{ReducerContext, Table};

use super::facing::{CellFacing, Facing};
use super::{world, world_spawn};
use crate::block_palette::highest_number;
use crate::definitions::content;
use crate::server_owner::require_owner;

const BLOCKS_PER_SECTION: usize = (SECTION_BLOCKS * SECTION_BLOCKS * SECTION_BLOCKS) as usize;

/// One 15-cube of blocks in a chunk column. `level` 0 is the bottom section.
/// `blocks` holds palette numbers (0 is air), x fastest, then z, then y, and
/// `facings` the way each block that does not face up faces (a torch on a wall).
/// A section with no row is all air. A section players changed is `edited`:
/// the world generator never replaces or clears it.
#[spacetimedb::table(
    accessor = section,
    public,
    index(accessor = by_position, btree(columns = [world_id, chunk_x, chunk_z, level]))
)]
pub struct Section {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    pub world_id: u32,
    pub chunk_x: i32,
    pub chunk_z: i32,
    pub level: u8,
    pub blocks: Vec<u16>,
    #[default(false)]
    pub edited: bool,
    pub facings: Vec<CellFacing>,
}

/// Stores a generated section, replacing any older copy unless players
/// edited it. Only the server owner (the world generator) may write, and only
/// inside the world.
#[spacetimedb::reducer]
pub fn submit_section(
    ctx: &ReducerContext,
    world_id: u32,
    chunk_x: i32,
    chunk_z: i32,
    level: u8,
    blocks: Vec<u16>,
) -> Result<(), String> {
    require_owner(ctx)?;
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    let world_type = content()
        .world_type(&world.world_type)
        .ok_or_else(|| format!("world {world_id} has unknown type '{}'", world.world_type))?;
    check_position(world_type, chunk_x, chunk_z, level)?;
    check_blocks(ctx, &blocks)?;
    // Update in place, keeping the row's ID, so clients see one update instead of
    // an insert plus a delete that they could apply in the wrong order.
    let existing = ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, level)).next();
    if existing.as_ref().is_some_and(|row| row.edited) {
        return Ok(());
    }
    let has_blocks = blocks.iter().any(|&block| block != 0);
    match (existing, has_blocks) {
        (Some(row), true) => {
            ctx.db.section().id().update(Section { blocks, facings: Vec::new(), ..row });
        }
        (Some(row), false) => {
            ctx.db.section().id().delete(row.id);
        }
        (None, true) => {
            ctx.db.section().insert(Section { id: 0, world_id, chunk_x, chunk_z, level, blocks, edited: false, facings: Vec::new() });
        }
        (None, false) => {}
    }
    Ok(())
}

/// Removes every stored section of a world that players did not edit, so the
/// world generator can rebuild it after its terrain definition changed. Only
/// the server owner may do this.
#[spacetimedb::reducer]
pub fn clear_sections(ctx: &ReducerContext, world_id: u32) -> Result<(), String> {
    require_owner(ctx)?;
    // The spawn goes too: the generator records it again once the new sections are stored.
    ctx.db.world_spawn().world_id().delete(world_id);
    let ids: Vec<u64> =
        ctx.db.section().iter().filter(|section| section.world_id == world_id && !section.edited).map(|section| section.id).collect();
    log::info!("clearing {} sections of world {world_id}", ids.len());
    for id in ids {
        ctx.db.section().id().delete(id);
    }
    Ok(())
}

/// The palette number of a block (x east, y up, z south); 0 for air.
pub(super) fn block_at(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> u16 {
    if u8::try_from(y.div_euclid(i64::from(SECTION_BLOCKS))).is_err() { return 0; }
    let (key, index) = locate([x, y, z]);
    ctx.db.section().by_position().filter((world_id, key.0, key.1, key.2)).next().map_or(0, |row| row.blocks[index])
}

/// The way a block faces: up unless it was placed facing another way.
pub(super) fn facing_at(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> content::Facing {
    if u8::try_from(y.div_euclid(i64::from(SECTION_BLOCKS))).is_err() { return content::Facing::Up; }
    let (key, index) = locate([x, y, z]);
    let row = ctx.db.section().by_position().filter((world_id, key.0, key.1, key.2)).next();
    let entry = row.and_then(|row| row.facings.into_iter().find(|entry| usize::from(entry.cell) == index));
    entry.map_or(content::Facing::Up, |entry| entry.facing.into())
}

/// Whether any land of a world is stored.
pub(super) fn has_land(ctx: &ReducerContext, world_id: u32) -> bool {
    ctx.db.section().by_position().filter(world_id).next().is_some()
}

/// Whether world generation has stored the chunk column a block is in (its bottom section exists).
pub(super) fn is_generated(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> bool {
    let ((chunk_x, chunk_z, _), _) = locate([x, y, z]);
    ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, 0u8)).next().is_some()
}

/// Changes one block, facing `facing` (air faces nowhere, so it keeps no facing), and marks its section edited.
/// The position must be inside the world.
pub(super) fn set_block(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3], number: u16, facing: content::Facing) {
    let ((chunk_x, chunk_z, level), index) = locate([x, y, z]);
    let facing = if number == 0 { content::Facing::Up } else { facing };
    match ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, level)).next() {
        Some(mut row) => {
            row.blocks[index] = number;
            set_facing(&mut row.facings, index, facing);
            ctx.db.section().id().update(Section { edited: true, ..row });
        }
        None => {
            let mut blocks = vec![0; BLOCKS_PER_SECTION];
            blocks[index] = number;
            let mut facings = Vec::new();
            set_facing(&mut facings, index, facing);
            ctx.db.section().insert(Section { id: 0, world_id, chunk_x, chunk_z, level, blocks, edited: true, facings });
        }
    }
}

/// Records the way the block at `index` faces; a block facing up needs no entry.
fn set_facing(facings: &mut Vec<CellFacing>, index: usize, facing: content::Facing) {
    facings.retain(|entry| usize::from(entry.cell) != index);
    if facing != content::Facing::Up {
        facings.push(CellFacing { cell: index as u16, facing: Facing::from(facing) });
    }
}

/// The section a block is in, as (chunk x, chunk z, level), and its index in the section.
fn locate([x, y, z]: [i64; 3]) -> ((i32, i32, u8), usize) {
    let side = i64::from(SECTION_BLOCKS);
    let key = (x.div_euclid(side) as i32, z.div_euclid(side) as i32, y.div_euclid(side) as u8);
    let [local_x, local_y, local_z] = [x, y, z].map(|coordinate| coordinate.rem_euclid(side) as usize);
    let side = side as usize;
    (key, local_x + side * (local_z + side * local_y))
}

fn check_position(world_type: &WorldType, chunk_x: i32, chunk_z: i32, level: u8) -> Result<(), String> {
    let half_chunks = (world_type.size / SECTION_BLOCKS / 2) as i32;
    let levels = world_type.height / SECTION_BLOCKS;
    let inside = |chunk: i32| (-half_chunks..half_chunks).contains(&chunk);
    if inside(chunk_x) && inside(chunk_z) && u32::from(level) < levels {
        return Ok(());
    }
    Err(format!("section ({chunk_x}, {chunk_z}) level {level} is outside {}", world_type.id))
}

fn check_blocks(ctx: &ReducerContext, blocks: &[u16]) -> Result<(), String> {
    if blocks.len() != BLOCKS_PER_SECTION {
        return Err(format!("a section has {BLOCKS_PER_SECTION} blocks, got {}", blocks.len()));
    }
    let highest = highest_number(ctx);
    match blocks.iter().find(|&&block| block > highest) {
        Some(block) => Err(format!("block number {block} is not in the palette (highest is {highest})")),
        None => Ok(()),
    }
}
