//! Sections: the 15-cubes of blocks that worlds are stored, sent and drawn in.

use content::{SECTION_BLOCKS, WorldType};
use spacetimedb::{ReducerContext, SpacetimeType, Table};

use super::edit::block_of;
use super::facing::{CellFacing, Facing};
use super::footprint::CellPart;
use super::new_map::check_generated_for;
use super::{world, world_spawn};
use crate::block_palette::highest_number;
use crate::definitions::content;
use crate::server_owner::require_owner;

pub(super) const BLOCKS_PER_SECTION: usize = (SECTION_BLOCKS * SECTION_BLOCKS * SECTION_BLOCKS) as usize;

/// One 15-cube of blocks in a chunk column. `level` 0 is the bottom section.
/// `blocks` holds palette numbers (0 is air), x fastest, then z, then y, and
/// `facings` the way each block that does not face up faces (a torch on a wall), and `parts` which part
/// of a block taking several cells each of its other cells holds (a tall torch's upper half).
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
    pub parts: Vec<CellPart>,
}

/// One section of a chunk column as the world generator sends it, with the later parts of the plants taking
/// several cells it grew (tall grass's upper half).
#[derive(SpacetimeType)]
pub struct ColumnSection {
    pub level: u8,
    pub blocks: Vec<u16>,
    pub parts: Vec<CellPart>,
}

/// Stores the generated sections of one chunk column in one call, so the game receives one
/// update instead of one per section. Each replaces any older copy unless players edited it.
/// Only the server owner (the world generator) may write, only inside the world, and only
/// land of the map `seed` grows, once the old map is gone (`check_generated_for`).
#[spacetimedb::reducer]
pub fn submit_sections(
    ctx: &ReducerContext,
    world_id: u32,
    seed: u64,
    chunk_x: i32,
    chunk_z: i32,
    sections: Vec<ColumnSection>,
) -> Result<(), String> {
    require_owner(ctx)?;
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    check_generated_for(ctx, &world, seed)?;
    let world_type = content()
        .world_type(&world.world_type)
        .ok_or_else(|| format!("world {world_id} has unknown type '{}'", world.world_type))?;
    let highest = highest_number(ctx);
    for ColumnSection { level, blocks, parts } in sections {
        check_blocks(highest, &blocks)?;
        store_section(ctx, world_type, world_id, (chunk_x, chunk_z, level), blocks, parts)?;
    }
    super::columns::reconcile(ctx, world_id, chunk_x, chunk_z);
    Ok(())
}

fn store_section(
    ctx: &ReducerContext,
    world_type: &WorldType,
    world_id: u32,
    (chunk_x, chunk_z, level): (i32, i32, u8),
    blocks: Vec<u16>,
    parts: Vec<CellPart>,
) -> Result<(), String> {
    check_position(world_type, chunk_x, chunk_z, level)?;
    check_parts(ctx, &blocks, &parts)?;
    // Update in place, keeping the row's ID, so clients see one update instead of
    // an insert plus a delete that they could apply in the wrong order.
    let existing = ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, level)).next();
    if existing.as_ref().is_some_and(|row| row.edited) {
        return Ok(());
    }
    let has_blocks = blocks.iter().any(|&block| block != 0);
    match (existing, has_blocks) {
        (Some(row), true) => {
            ctx.db.section().id().update(Section { blocks, facings: Vec::new(), parts, ..row });
        }
        (Some(row), false) => {
            ctx.db.section().id().delete(row.id);
        }
        (None, true) => {
            let row = Section { id: 0, world_id, chunk_x, chunk_z, level, blocks, edited: false, facings: Vec::new(), parts };
            ctx.db.section().insert(row);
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
    super::columns::rebuild_after_clear(ctx, world_id);
    Ok(())
}

/// The palette number of a block (x east, y up, z south); 0 for air.
pub(super) fn block_at(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> u16 {
    if u8::try_from(y.div_euclid(i64::from(SECTION_BLOCKS))).is_err() { return 0; }
    let (key, index) = locate([x, y, z]);
    ctx.db.section().by_position().filter((world_id, key.0, key.1, key.2)).next().map_or(0, |row| row.blocks[index])
}

/// The height of the highest block of the column (x, z), at or below `y`, whose palette number `wanted` accepts,
/// reading each stored section of the column once; `None` when there is none.
pub(super) fn highest_below(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3], wanted: impl Fn(u16) -> bool) -> Option<i64> {
    let top_level = y.div_euclid(i64::from(SECTION_BLOCKS)).min(i64::from(u8::MAX));
    (0..=top_level).rev().find_map(|level| highest_in_section(ctx, world_id, [x, y, z], level as u8, &wanted))
}

/// Like `highest_below`, within the section at `level` alone.
fn highest_in_section(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3], level: u8, wanted: &impl Fn(u16) -> bool) -> Option<i64> {
    let side = i64::from(SECTION_BLOCKS);
    let bottom = i64::from(level) * side;
    let ((chunk_x, chunk_z, _), _) = locate([x, bottom, z]);
    let row = ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, level)).next()?;
    let highest = (y - bottom).min(side - 1);
    (0..=highest).rev().map(|local| bottom + local).find(|&height| wanted(row.blocks[locate([x, height, z]).1]))
}

/// The way a block faces: up unless it was placed facing another way.
pub(super) fn facing_at(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> content::Facing {
    let Some((row, index)) = row_at(ctx, world_id, at) else { return content::Facing::Up };
    let entry = row.facings.into_iter().find(|entry| usize::from(entry.cell) == index);
    entry.map_or(content::Facing::Up, |entry| entry.facing.into())
}

/// Which part of its block a cell holds: 0 for the cell it was placed in, and for every block taking one cell.
pub(super) fn part_at(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> u16 {
    let Some((row, index)) = row_at(ctx, world_id, at) else { return 0 };
    row.parts.into_iter().find(|entry| usize::from(entry.cell) == index).map_or(0, |entry| entry.part)
}

/// The stored section holding a block and the block's index in it.
fn row_at(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> Option<(Section, usize)> {
    u8::try_from(y.div_euclid(i64::from(SECTION_BLOCKS))).ok()?;
    let (key, index) = locate([x, y, z]);
    ctx.db.section().by_position().filter((world_id, key.0, key.1, key.2)).next().map(|row| (row, index))
}

/// Whether any land of a world is stored.
pub(super) fn has_land(ctx: &ReducerContext, world_id: u32) -> bool {
    ctx.db.section().by_position().filter(world_id).next().is_some()
}

/// Deletes one world's terrain directly through its index without reading block arrays into Rust.
pub(super) fn remove_all_in(ctx: &ReducerContext, world_id: u32) -> u64 {
    super::columns::remove_all(ctx, world_id);
    ctx.db.section().by_position().delete(world_id)
}

/// Removes every stored section of the chunk column that holds the point (x, z), in blocks.
pub(super) fn remove_column(ctx: &ReducerContext, world_id: u32, [x, z]: [f64; 2]) {
    let side = f64::from(SECTION_BLOCKS);
    let (chunk_x, chunk_z) = ((x / side).floor() as i32, (z / side).floor() as i32);
    super::columns::remove_column(ctx, world_id, chunk_x, chunk_z);
    ctx.db.section().by_position().delete((world_id, chunk_x, chunk_z));
}

/// Whether world generation has stored the chunk column a block is in (its bottom section exists).
pub(super) fn is_generated(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> bool {
    let ((chunk_x, chunk_z, _), _) = locate([x, y, z]);
    ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, 0u8)).next().is_some()
}

/// One cell as `set_block` writes it: a palette number (0 for air), the way the block faces and which of its parts the
/// cell holds (0 for blocks taking one cell).
pub(super) struct Cell {
    pub number: u16,
    pub facing: content::Facing,
    pub part: u16,
}

impl Cell {
    pub const AIR: Cell = Cell { number: 0, facing: content::Facing::Up, part: 0 };
}

/// Changes one cell (air faces nowhere and is no part, so it keeps neither) and marks its section edited.
/// The position must be inside the world.
pub(super) fn set_block(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3], cell: Cell) {
    let ((chunk_x, chunk_z, level), index) = locate([x, y, z]);
    let Cell { number, facing, part } = if cell.number == 0 { Cell::AIR } else { cell };
    let mut row = ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, level)).next().unwrap_or_else(|| Section {
        id: 0,
        world_id,
        chunk_x,
        chunk_z,
        level,
        blocks: vec![0; BLOCKS_PER_SECTION],
        edited: true,
        facings: Vec::new(),
        parts: Vec::new(),
    });
    row.blocks[index] = number;
    row.facings.retain(|entry| usize::from(entry.cell) != index);
    if facing != content::Facing::Up {
        row.facings.push(CellFacing { cell: index as u16, facing: Facing::from(facing) });
    }
    row.parts.retain(|entry| usize::from(entry.cell) != index);
    if part != 0 {
        row.parts.push(CellPart { cell: index as u16, part });
    }
    if row.id == 0 {
        ctx.db.section().insert(row);
    } else {
        ctx.db.section().id().update(Section { edited: true, ..row });
    }
}

/// The section a block is in, as (chunk x, chunk z, level), and its index in the section.
/// The blocks of one stored section, by chunk x, chunk z and level, for readers of many blocks at once (creatures
/// thinking); None when it holds only air.
pub fn section_blocks(ctx: &ReducerContext, world_id: u32, (chunk_x, chunk_z, level): (i32, i32, u8)) -> Option<Vec<u16>> {
    ctx.db.section().by_position().filter((world_id, chunk_x, chunk_z, level)).next().map(|row| row.blocks)
}

/// Which section holds a block (chunk x, chunk z, level), and the block's index in that section's `blocks`.
pub fn locate([x, y, z]: [i64; 3]) -> ((i32, i32, u8), usize) {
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

/// Each part entry names a cell holding a block taking several cells, once, with a later part that block has.
fn check_parts(ctx: &ReducerContext, blocks: &[u16], parts: &[CellPart]) -> Result<(), String> {
    let mut cells = std::collections::HashSet::new();
    for entry in parts {
        let block = blocks.get(usize::from(entry.cell)).and_then(|&number| block_of(ctx, number));
        let has_part = block.is_some_and(|(_, block)| (1..block.footprint.parts()).contains(&entry.part));
        if !has_part || !cells.insert(entry.cell) {
            return Err(format!("part {} of cell {} is not a later part of a block there", entry.part, entry.cell));
        }
    }
    Ok(())
}

fn check_blocks(highest: u16, blocks: &[u16]) -> Result<(), String> {
    if blocks.len() != BLOCKS_PER_SECTION {
        return Err(format!("a section has {BLOCKS_PER_SECTION} blocks, got {}", blocks.len()));
    }
    match blocks.iter().find(|&&block| block > highest) {
        Some(block) => Err(format!("block number {block} is not in the palette (highest is {highest})")),
        None => Ok(()),
    }
}
