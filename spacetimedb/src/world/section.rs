//! Sections: the 15-cubes of blocks that worlds are stored, sent and drawn in.
//!
//! The world generator's land is stored packed in `generated_section`, which only the server reads: the game
//! generates the same land itself. A section players or fluids changed moves, unpacked, to `section`, which every
//! game receives. A position has a row in one of the two at most, and a position with none holds only air. Every
//! read and write of blocks goes through this file, so callers never know which table holds a section.

use std::collections::BTreeSet;
use std::time::Duration;

use content::{SECTION_BLOCKS, WorldType};
use spacetimedb::{ReducerContext, ScheduleAt, SpacetimeType, Table};

use super::edit::block_of;
use super::facing::{CellFacing, Facing};
use super::footprint::CellPart;
use super::new_map::check_generated_for;
use super::orientation::GeneratedOrientation;
use super::{world, world_spawn};
use crate::block_palette::highest_number;
use crate::definitions::content;
use crate::server_owner::require_owner;

pub(super) const BLOCKS_PER_SECTION: usize = (SECTION_BLOCKS * SECTION_BLOCKS * SECTION_BLOCKS) as usize;
/// The most chunk columns one `submit_columns` call may store, so one transaction stays short.
const MOST_COLUMNS_PER_CALL: usize = 64;
/// How many old unpacked sections `pack_old_sections` moves per transaction (at least), how many slices of one chunk x
/// it looks through at most, and the pause between two batches in which players' calls run.
const PACKING_BATCH: usize = 256;
const SLICES_PER_BATCH: u32 = 256;
const PACKING_PAUSE: Duration = Duration::from_millis(20);
/// Rows of `section` a full scan may read to find old sections: the host collects every row of a scan before the
/// module sees one, so with millions of old rows a scan costs most of a minute. Past this many rows `start_packing`
/// runs the batched walk instead, which then reads only the edited sections left, a slice at a time.
const SCANNABLE_SECTIONS: u64 = 10_000;

/// One 15-cube of blocks in a chunk column that players (or flowing fluids) changed. `level` 0 is the bottom section.
/// `blocks` holds palette numbers (0 is air), x fastest, then z, then y, and
/// `facings` the way each block that does not face up faces (a torch on a wall), and `parts` which part
/// of a block taking several cells each of its other cells holds (a tall torch's upper half).
/// A section with no row is all air. A section players changed is `edited`:
/// the world generator never replaces or clears it. Every row stored now is edited; an unedited row is generated land
/// stored before it moved to `generated_section`, which `pack_old_sections` moves there.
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

/// One section as the world generator made it, packed (`sections::pack`), with the later parts of the plants taking
/// several cells it grew. Packed cells also carry non-upright facings. Only the server reads it: about 200 bytes instead of 6.75 KB,
/// so the land fits in the table's pages instead of one file each in every snapshot.
#[spacetimedb::table(
    accessor = generated_section,
    index(accessor = by_position, btree(columns = [world_id, chunk_x, chunk_z, level]))
)]
pub struct GeneratedSection {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    pub world_id: u32,
    pub chunk_x: i32,
    pub chunk_z: i32,
    pub level: u8,
    pub packed: Vec<u8>,
    pub parts: Vec<CellPart>,
}

/// One section of a chunk column as the world generator sends it: its blocks packed (`sections::pack`), with the
/// later parts of the plants taking several cells it grew (tall grass's upper half).
#[derive(SpacetimeType)]
pub struct PackedSection {
    pub level: u8,
    pub packed: Vec<u8>,
    pub parts: Vec<CellPart>,
}

/// The generated sections of one chunk column.
#[derive(SpacetimeType)]
pub struct ColumnSections {
    pub chunk_x: i32,
    pub chunk_z: i32,
    pub sections: Vec<PackedSection>,
}

/// Stores the generated sections of several chunk columns in one transaction: each replaces any older copy unless
/// players edited it. One refused section refuses the whole call. Only the server owner (the world generator) may
/// write, only inside the world, and only land of the map `seed` grows, once the old map is gone
/// (`check_generated_for`).
#[spacetimedb::reducer]
pub fn submit_columns(ctx: &ReducerContext, world_id: u32, seed: u64, columns: Vec<ColumnSections>) -> Result<(), String> {
    require_owner(ctx)?;
    if columns.len() > MOST_COLUMNS_PER_CALL {
        return Err(format!("at most {MOST_COLUMNS_PER_CALL} columns per call, got {}", columns.len()));
    }
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    check_generated_for(ctx, &world, seed)?;
    let world_type = content()
        .world_type(&world.world_type)
        .ok_or_else(|| format!("world {world_id} has unknown type '{}'", world.world_type))?;
    let highest = highest_number(ctx);
    for ColumnSections { chunk_x, chunk_z, sections } in columns {
        for PackedSection { level, packed, parts } in sections {
            let cells = sections::unpack_with_facings(&packed, BLOCKS_PER_SECTION)
                .map_err(|err| format!("section ({chunk_x}, {chunk_z}) level {level}: {err}"))?;
            check_blocks(highest, &cells.blocks)?;
            check_facings(ctx, &cells)?;
            store_generated(ctx, world_type, world_id, (chunk_x, chunk_z, level), &cells, parts)?;
        }
        super::columns::reconcile(ctx, world_id, chunk_x, chunk_z);
    }
    Ok(())
}

fn store_generated(
    ctx: &ReducerContext,
    world_type: &WorldType,
    world_id: u32,
    (chunk_x, chunk_z, level): (i32, i32, u8),
    cells: &sections::Unpacked,
    parts: Vec<CellPart>,
) -> Result<(), String> {
    check_position(world_type, chunk_x, chunk_z, level)?;
    let blocks = &cells.blocks;
    check_parts(ctx, blocks, &parts)?;
    let key = (world_id, chunk_x, chunk_z, level);
    if let Some(row) = ctx.db.section().by_position().filter(key).next() {
        if row.edited {
            return Ok(());
        }
        ctx.db.section().id().delete(row.id);
    }
    // Update in place, keeping the row's ID.
    let existing = ctx.db.generated_section().by_position().filter(key).next();
    let packed = sections::pack_with_facings(blocks, &cells.facings);
    let has_blocks = blocks.iter().any(|&block| block != 0);
    match (existing, has_blocks) {
        (Some(row), true) => {
            ctx.db.generated_section().id().update(GeneratedSection { packed, parts, ..row });
        }
        (Some(row), false) => {
            ctx.db.generated_section().id().delete(row.id);
        }
        (None, true) => {
            let row = GeneratedSection { id: 0, world_id, chunk_x, chunk_z, level, packed, parts };
            ctx.db.generated_section().insert(row);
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
    if ctx.db.packing_timer().count() > 0 {
        return Err("old sections are still being packed; rebuild again once the server logs that every generated section is packed".to_string());
    }
    // The spawn goes too: the generator records it again once the new sections are stored.
    ctx.db.world_spawn().world_id().delete(world_id);
    let old: Vec<u64> =
        ctx.db.section().iter().filter(|section| section.world_id == world_id && !section.edited).map(|section| section.id).collect();
    for &id in &old {
        ctx.db.section().id().delete(id);
    }
    let generated = ctx.db.generated_section().by_position().delete(world_id);
    log::info!("clearing {} sections of world {world_id}", generated + old.len() as u64);
    super::columns::rebuild_after_clear(ctx, world_id);
    Ok(())
}

/// The old unpacked generated sections waiting to move to `generated_section`, and where the next batch looks: the
/// slice of one world's sections at chunk x `chunk_x` (`world_id` 0 before the first batch). Only the server reads it.
#[spacetimedb::table(accessor = packing_timer, scheduled(pack_old_sections))]
pub struct PackingTimer {
    #[primary_key]
    #[auto_inc]
    scheduled_id: u64,
    scheduled_at: ScheduleAt,
    #[default(0)]
    world_id: u32,
    #[default(0)]
    chunk_x: i32,
}

/// Starts moving the generated sections stored unpacked in `section` to `generated_section`, unless that is under way
/// or there are none. `sync_content` calls it, so it starts when the world generator does.
pub fn start_packing(ctx: &ReducerContext) {
    if ctx.db.packing_timer().count() > 0 {
        return;
    }
    let many = ctx.db.section().count() > SCANNABLE_SECTIONS;
    if !many && !ctx.db.section().iter().any(|row| !row.edited) {
        return;
    }
    log::info!("packing the generated sections stored unpacked");
    ctx.db.packing_timer().insert(PackingTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Time(ctx.timestamp), world_id: 0, chunk_x: 0 });
}

/// Moves the old unpacked generated sections of the next slices of chunk x to `generated_section`, keeping every block
/// and part, until it moved a batch or looked through `SLICES_PER_BATCH` slices, then waits a moment for players' calls
/// before the next batch. Each slice is read through the position index: a scan of the whole table would collect
/// every row first. Edited sections stay where they are.
#[spacetimedb::reducer]
pub fn pack_old_sections(ctx: &ReducerContext, timer: PackingTimer) -> Result<(), String> {
    if ctx.sender() != ctx.database_identity() {
        return Err("only the server packs old sections".to_string());
    }
    let mut worlds: Vec<(u32, i32)> = ctx.db.world().iter()
        .filter_map(|world| content().world_type(&world.world_type).map(|world_type| (world.id, (world_type.size / SECTION_BLOCKS / 2) as i32)))
        .collect();
    worlds.sort_unstable();
    let first = worlds.iter().find(|&&(id, _)| id >= timer.world_id.max(1));
    let mut at = match first {
        Some(&(id, half)) if id == timer.world_id => (id, timer.chunk_x.max(-half)),
        Some(&(id, half)) => (id, -half),
        None => {
            log::info!("every generated section is packed");
            return Ok(());
        }
    };
    let (mut moved, mut slices) = (0, 0);
    while moved < PACKING_BATCH && slices < SLICES_PER_BATCH {
        let half = worlds.iter().find(|&&(id, _)| id == at.0).map_or(0, |&(_, half)| half);
        if at.1 >= half {
            let Some(&(id, half)) = worlds.iter().find(|&&(id, _)| id > at.0) else {
                log::info!("every generated section is packed");
                return Ok(());
            };
            at = (id, -half);
            continue;
        }
        let old: Vec<Section> = ctx.db.section().by_position().filter((at.0, at.1)).filter(|row| !row.edited).collect();
        move_to_packed(ctx, &old);
        moved += old.len();
        slices += 1;
        at.1 += 1;
    }
    let (world_id, chunk_x) = at;
    ctx.db.packing_timer().insert(PackingTimer { scheduled_id: 0, scheduled_at: ScheduleAt::Time(ctx.timestamp + PACKING_PAUSE), world_id, chunk_x });
    Ok(())
}

fn move_to_packed(ctx: &ReducerContext, old: &[Section]) {
    for row in old {
        let key = (row.world_id, row.chunk_x, row.chunk_z, row.level);
        let has_blocks = row.blocks.iter().any(|&block| block != 0);
        if has_blocks && ctx.db.generated_section().by_position().filter(key).next().is_none() {
            let (world_id, chunk_x, chunk_z, level) = key;
            let facings: Vec<_> = row.facings.iter().map(|entry| (entry.cell, content::Facing::from(entry.facing).number())).collect();
            let packed = sections::pack_with_facings(&row.blocks, &facings);
            ctx.db.generated_section().insert(GeneratedSection { id: 0, world_id, chunk_x, chunk_z, level, packed, parts: row.parts.clone() });
        }
        ctx.db.section().id().delete(row.id);
        // Saves from before receipts lack some; after packing, every stored column has one.
        if row.level == 0 {
            super::columns::reconcile(ctx, row.world_id, row.chunk_x, row.chunk_z);
        }
    }
}

/// A stored section as read: an unpacked row of `section`, or a packed row of `generated_section`.
enum Stored {
    Unpacked(Section),
    Packed(GeneratedSection),
}

impl Stored {
    fn block(&self, index: usize) -> u16 {
        match self {
            Stored::Unpacked(row) => row.blocks[index],
            Stored::Packed(row) => sections::get(&row.packed, index).expect("the server packs every generated section it stores"),
        }
    }

    fn into_blocks(self) -> Vec<u16> {
        match self {
            Stored::Unpacked(row) => row.blocks,
            Stored::Packed(row) => unpack_stored(&row.packed),
        }
    }

    fn facing(&self, index: usize) -> content::Facing {
        match self {
            Stored::Unpacked(row) => row.facings.iter().find(|entry| usize::from(entry.cell) == index).map_or(content::Facing::Up, |entry| entry.facing.into()),
            Stored::Packed(row) => content::Facing::from_number(sections::facing(&row.packed, index).expect("stored section packing is valid")).expect("stored facing is valid"),
        }
    }

    fn part(&self, index: usize) -> u16 {
        let parts = match self {
            Stored::Unpacked(row) => &row.parts,
            Stored::Packed(row) => &row.parts,
        };
        parts.iter().find(|entry| usize::from(entry.cell) == index).map_or(0, |entry| entry.part)
    }
}

fn unpack_stored(packed: &[u8]) -> Vec<u16> {
    sections::unpack(packed, BLOCKS_PER_SECTION).expect("the server packs every generated section it stores")
}

fn stored(ctx: &ReducerContext, world_id: u32, (chunk_x, chunk_z, level): (i32, i32, u8)) -> Option<Stored> {
    let key = (world_id, chunk_x, chunk_z, level);
    if let Some(row) = ctx.db.section().by_position().filter(key).next() {
        return Some(Stored::Unpacked(row));
    }
    ctx.db.generated_section().by_position().filter(key).next().map(Stored::Packed)
}

/// The palette number of a block (x east, y up, z south); 0 for air.
pub(super) fn block_at(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> u16 {
    if u8::try_from(y.div_euclid(i64::from(SECTION_BLOCKS))).is_err() { return 0; }
    let (key, index) = locate([x, y, z]);
    stored(ctx, world_id, key).map_or(0, |section| section.block(index))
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
    let section = stored(ctx, world_id, (chunk_x, chunk_z, level))?;
    let highest = (y - bottom).min(side - 1);
    (0..=highest).rev().map(|local| bottom + local).find(|&height| wanted(section.block(locate([x, height, z]).1)))
}

/// The way a block faces: up unless it was placed facing another way.
pub(super) fn facing_at(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> content::Facing {
    let Some((section, index)) = stored_at(ctx, world_id, at) else { return content::Facing::Up };
    section.facing(index)
}

/// Which part of its block a cell holds: 0 for the cell it was placed in, and for every block taking one cell.
pub(super) fn part_at(ctx: &ReducerContext, world_id: u32, at: [i64; 3]) -> u16 {
    let Some((section, index)) = stored_at(ctx, world_id, at) else { return 0 };
    section.part(index)
}

/// The stored section holding a block and the block's index in it.
fn stored_at(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> Option<(Stored, usize)> {
    u8::try_from(y.div_euclid(i64::from(SECTION_BLOCKS))).ok()?;
    let (key, index) = locate([x, y, z]);
    stored(ctx, world_id, key).map(|section| (section, index))
}

/// Whether any land of a world is stored. Every stored column has a small receipt (`pack_old_sections` adds those old
/// saves lack), so this reads receipts and the few edited sections, never the packed land.
pub(super) fn has_land(ctx: &ReducerContext, world_id: u32) -> bool {
    super::columns::any_in(ctx, world_id) || ctx.db.section().by_position().filter(world_id).next().is_some()
}

/// Deletes one world's terrain directly through its indexes without reading block arrays into Rust.
pub(super) fn remove_all_in(ctx: &ReducerContext, world_id: u32) -> u64 {
    super::columns::remove_all(ctx, world_id);
    ctx.db.generated_section().by_position().delete(world_id) + ctx.db.section().by_position().delete(world_id)
}

/// Removes every stored section of the chunk column that holds the point (x, z), in blocks.
pub(super) fn remove_column(ctx: &ReducerContext, world_id: u32, [x, z]: [f64; 2]) {
    let side = f64::from(SECTION_BLOCKS);
    let (chunk_x, chunk_z) = ((x / side).floor() as i32, (z / side).floor() as i32);
    super::columns::remove_column(ctx, world_id, chunk_x, chunk_z);
    ctx.db.generated_section().by_position().delete((world_id, chunk_x, chunk_z));
    ctx.db.section().by_position().delete((world_id, chunk_x, chunk_z));
}

/// Whether world generation has stored the chunk column a block is in (its bottom section exists).
pub(super) fn is_generated(ctx: &ReducerContext, world_id: u32, [x, y, z]: [i64; 3]) -> bool {
    let ((chunk_x, chunk_z, _), _) = locate([x, y, z]);
    column_stored(ctx, world_id, chunk_x, chunk_z)
}

/// Whether the chunk column's bottom section is stored, generated or edited.
pub(super) fn column_stored(ctx: &ReducerContext, world_id: u32, chunk_x: i32, chunk_z: i32) -> bool {
    let key = (world_id, chunk_x, chunk_z, 0u8);
    ctx.db.generated_section().by_position().filter(key).next().is_some() || ctx.db.section().by_position().filter(key).next().is_some()
}

/// Every chunk column of a world whose bottom section is stored.
pub(super) fn stored_columns(ctx: &ReducerContext, world_id: u32) -> BTreeSet<(i32, i32)> {
    let generated = ctx.db.generated_section().by_position().filter(world_id).filter(|row| row.level == 0).map(|row| (row.chunk_x, row.chunk_z));
    let edited = ctx.db.section().by_position().filter(world_id).filter(|row| row.level == 0).map(|row| (row.chunk_x, row.chunk_z));
    generated.chain(edited).collect()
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
    let (key, index) = locate([x, y, z]);
    let Cell { number, facing, part } = if cell.number == 0 { Cell::AIR } else { cell };
    let mut row = edited_copy(ctx, world_id, key).unwrap_or_else(|| air_section(world_id, key));
    row.blocks[index] = number;
    row.facings.retain(|entry| usize::from(entry.cell) != index);
    if facing != content::Facing::Up {
        row.facings.push(CellFacing { cell: index as u16, facing: Facing::from(facing) });
    }
    row.parts.retain(|entry| usize::from(entry.cell) != index);
    if part != 0 {
        row.parts.push(CellPart { cell: index as u16, part });
    }
    save_edited(ctx, row);
}

/// The stored section at a position as an edited section to change: its `section` row, or a new unsaved one holding
/// its generated blocks and parts; `None` when nothing is stored there (all air).
pub(super) fn edited_copy(ctx: &ReducerContext, world_id: u32, key: (i32, i32, u8)) -> Option<Section> {
    match stored(ctx, world_id, key)? {
        Stored::Unpacked(row) => Some(row),
        Stored::Packed(row) => {
            let cells = sections::unpack_with_facings(&row.packed, BLOCKS_PER_SECTION).expect("stored section packing is valid");
            let facings = cells.facings.into_iter().map(|(cell, facing)| CellFacing {
                cell, facing: content::Facing::from_number(facing).expect("stored facing is valid").into(),
            }).collect();
            Some(Section { blocks: cells.blocks, facings, parts: row.parts, ..air_section(world_id, key) })
        }
    }
}

/// A new unsaved edited section of air.
pub(super) fn air_section(world_id: u32, (chunk_x, chunk_z, level): (i32, i32, u8)) -> Section {
    Section { id: 0, world_id, chunk_x, chunk_z, level, blocks: vec![0; BLOCKS_PER_SECTION], edited: true, facings: Vec::new(), parts: Vec::new() }
}

/// Stores a changed section, marked edited, in place of its generated copy.
pub(super) fn save_edited(ctx: &ReducerContext, row: Section) {
    if row.id == 0 {
        ctx.db.generated_section().by_position().delete((row.world_id, row.chunk_x, row.chunk_z, row.level));
        ctx.db.section().insert(Section { edited: true, ..row });
    } else {
        ctx.db.section().id().update(Section { edited: true, ..row });
    }
}

/// The section a block is in, as (chunk x, chunk z, level), and its index in the section.
/// The blocks of one stored section, by chunk x, chunk z and level, for readers of many blocks at once (creatures
/// thinking); None when it holds only air.
pub fn section_blocks(ctx: &ReducerContext, world_id: u32, key: (i32, i32, u8)) -> Option<Vec<u16>> {
    stored(ctx, world_id, key).map(Stored::into_blocks)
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

fn check_facings(ctx: &ReducerContext, cells: &sections::Unpacked) -> Result<(), String> {
    for &(cell, number) in &cells.facings {
        let facing = content::Facing::from_number(number).expect("the packing checks facing numbers");
        let block = block_of(ctx, cells.blocks[usize::from(cell)]).map(|(_, block)| block);
        if !block.is_some_and(|block| block.facing_against(facing) == Some(facing)) {
            return Err(format!("cell {cell} cannot face {}", facing.name()));
        }
    }
    Ok(())
}

#[derive(Default)]
pub(super) struct OrientationChanges {
    pub changed: usize,
    pub matched: usize,
    pub different: usize,
    pub absent: usize,
}

impl OrientationChanges {
    pub fn add(&mut self, other: Self) {
        self.changed += other.changed;
        self.matched += other.matched;
        self.different += other.different;
        self.absent += other.absent;
    }
}

pub(super) fn orient_generated(ctx: &ReducerContext, world_id: u32, patch: GeneratedOrientation, check_only: bool) -> Result<OrientationChanges, String> {
    let key = (world_id, patch.chunk_x, patch.chunk_z, patch.level);
    let Some(row) = ctx.db.generated_section().by_position().filter(key).next() else {
        return Ok(OrientationChanges { absent: patch.cells.len(), ..Default::default() });
    };
    let cells = sections::unpack_with_facings(&row.packed, BLOCKS_PER_SECTION).expect("stored section packing is valid");
    let (facings, totals) = oriented_facings(ctx, &cells, &patch)?;
    if check_only && totals.changed > 0 { return Err(format!("{} generated log axes are not stored", totals.changed)); }
    if totals.changed > 0 {
        let packed = sections::pack_with_facings(&cells.blocks, &facings);
        ctx.db.generated_section().id().update(GeneratedSection { packed, ..row });
    }
    Ok(totals)
}

fn oriented_facings(ctx: &ReducerContext, stored: &sections::Unpacked, patch: &GeneratedOrientation) -> Result<(Vec<(u16, u8)>, OrientationChanges), String> {
    let mut facings: std::collections::BTreeMap<_, _> = stored.facings.iter().copied().collect();
    let mut totals = OrientationChanges::default();
    for entry in &patch.cells {
        check_orientation(ctx, entry)?;
        let actual = stored.blocks.get(usize::from(entry.cell)).ok_or("orientation cell is past the section")?;
        if *actual != entry.number { totals.different += 1; continue; }
        totals.matched += 1;
        let facing = content::Facing::from(entry.facing).number();
        if facings.insert(entry.cell, facing) != Some(facing) { totals.changed += 1; }
    }
    Ok((facings.into_iter().collect(), totals))
}

fn check_orientation(ctx: &ReducerContext, entry: &super::orientation::OrientedCell) -> Result<(), String> {
    let (_, block) = block_of(ctx, entry.number).ok_or("orientation block is not in the palette")?;
    let facing = content::Facing::from(entry.facing);
    if block.rotation != content::BlockRotation::Axis || !matches!(facing, content::Facing::East | content::Facing::South) {
        return Err("generated orientation patches name only horizontal axes of rotatable blocks".into());
    }
    Ok(())
}
