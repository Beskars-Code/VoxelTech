//! Validates borrowed C buffers without copying block sections or child volumes.

use std::collections::HashSet;

use content::Facing;

use super::abi::*;
use super::cancel::Cancellation;
use super::volume::{BlockState, Columns, EditedSection, Key, Provenance, Run, SIDE};

pub(super) struct Volume<'a> {
    key: Key,
    provenance: Provenance,
    offsets: &'a [u32],
    runs: &'a [VtHorizonRun],
}

impl Columns for Volume<'_> {
    fn key(&self) -> Key { self.key }
    fn provenance(&self) -> Provenance { self.provenance }
    fn column(&self, line: usize) -> impl Iterator<Item = Run> {
        self.runs[self.offsets[line] as usize..self.offsets[line + 1] as usize].iter().map(|run| Run {
            bottom: i32::from(run.bottom), top: i32::from(run.top),
            state: BlockState { number: run.number, part: run.part, facing: Facing::from_number(run.facing).expect("validated facing") },
        })
    }
}

pub(super) fn key(x: i32, z: i32, level: u32) -> Option<Key> {
    (level <= u32::from(super::MAX_LEVEL)).then_some(Key { x, z, level: level as u8 })
}

/// The caller still owns pointer validity and lifetimes, as required by every unsafe C export.
pub(super) unsafe fn array<'a, T>(data: *const T, count: usize) -> Option<&'a [T]> {
    if count == 0 { return Some(&[]); }
    if data.is_null() || !data.is_aligned() { return None; }
    if count.checked_mul(size_of::<T>())? > isize::MAX as usize { return None; }
    Some(unsafe { std::slice::from_raw_parts(data, count) })
}

pub(super) unsafe fn volume<'a>(view: &VtHorizonVolumeView, height: i32, max_runs: usize, cancellation: &Cancellation) -> Option<Volume<'a>> {
    let key = key(view.tile_x, view.tile_z, view.level)?;
    if view.height != height as u32 || view.run_count > max_runs.min(SIDE * SIDE * height as usize) { return None; }
    let provenance = provenance(view.provenance, key.level)?;
    let offsets = unsafe { array(view.column_offsets, SIDE * SIDE + 1) }?;
    let runs = unsafe { array(view.runs, view.run_count) }?;
    if offsets[0] != 0 || offsets[SIDE * SIDE] as usize != runs.len() { return None; }
    for pair in offsets.windows(2) {
        cancellation.check()?;
        let column = runs.get(pair[0] as usize..pair[1] as usize)?;
        valid_column(column, height, cancellation)?;
    }
    Some(Volume { key, provenance, offsets, runs })
}

fn valid_column(runs: &[VtHorizonRun], height: i32, cancellation: &Cancellation) -> Option<()> {
    let mut top = 0;
    for run in runs {
        cancellation.check()?;
        if !valid_run(run, top, height) { return None; }
        top = i32::from(run.top);
    }
    (top == height).then_some(())
}

fn valid_run(run: &VtHorizonRun, bottom: i32, height: i32) -> bool {
    valid_interval(run, bottom, height) && valid_state(run)
}

fn valid_interval(run: &VtHorizonRun, bottom: i32, height: i32) -> bool {
    i32::from(run.bottom) == bottom && run.bottom < run.top && i32::from(run.top) <= height
}

fn valid_state(run: &VtHorizonRun) -> bool {
    let canonical_air = run.number != 0 || (run.part == 0 && run.facing == Facing::Up.number());
    run.reserved == 0 && Facing::from_number(run.facing).is_some() && canonical_air
}

fn provenance(value: u32, level: u8) -> Option<Provenance> {
    match (value, level) {
        (0, 0) => Some(Provenance::ExactLeaf),
        (1, 1..) => Some(Provenance::ReducedChildren { has_bootstrap: false }),
        (2, 1..) => Some(Provenance::SampledBootstrap),
        (3, 1..) => Some(Provenance::ReducedChildren { has_bootstrap: true }),
        _ => None,
    }
}

pub(super) fn provenance_number(value: Provenance) -> u32 {
    match value {
        Provenance::ExactLeaf => 0,
        Provenance::ReducedChildren { has_bootstrap: false } => 1,
        Provenance::SampledBootstrap => 2,
        Provenance::ReducedChildren { has_bootstrap: true } => 3,
    }
}

pub(super) unsafe fn children<'a>(data: *const VtHorizonVolumeView, parent: Key, height: i32, max_runs: usize, cancellation: &Cancellation) -> Option<[Volume<'a>; 4]> {
    if parent.level == 0 { return None; }
    let views = unsafe { array(data, 4) }?;
    let mut validated = Vec::with_capacity(4);
    for (index, view) in views.iter().enumerate() {
        if !valid_child(view, parent, index) { return None; }
        validated.push(unsafe { volume(view, height, max_runs, cancellation) }?);
    }
    validated.try_into().ok()
}

fn valid_child(view: &VtHorizonVolumeView, parent: Key, index: usize) -> bool {
    let expected_x = i64::from(parent.x) * 2 + (index % 2) as i64;
    let expected_z = i64::from(parent.z) * 2 + (index / 2) as i64;
    i64::from(view.tile_x) == expected_x && i64::from(view.tile_z) == expected_z && view.level == u32::from(parent.level) - 1
}

pub(super) unsafe fn sections<'a>(data: *const VtHorizonEditedSection, count: usize, height: i32, max_runs: usize, cancellation: &Cancellation) -> Option<Vec<EditedSection<'a>>> {
    if count > max_runs { return None; }
    let input = unsafe { array(data, count) }?;
    let mut unique = HashSet::new();
    let mut sections = Vec::with_capacity(count);
    for section in input {
        cancellation.check()?;
        if !unique.insert((section.chunk_x, section.chunk_z, section.level)) { return None; }
        sections.push(unsafe { section_input(section, height, cancellation) }?);
    }
    Some(sections)
}

unsafe fn section_input<'a>(section: &VtHorizonEditedSection, height: i32, cancellation: &Cancellation) -> Option<EditedSection<'a>> {
    if section.level < 0 || section.level >= (height + SIDE as i32 - 1) / SIDE as i32 { return None; }
    if section.facing_count > SIDE.pow(3) || section.part_count > SIDE.pow(3) { return None; }
    let blocks = unsafe { array(section.blocks, SIDE.pow(3)) }?;
    let facings = unsafe { array(section.facings, section.facing_count) }?;
    let parts = unsafe { array(section.parts, section.part_count) }?;
    valid_sparse(facings.iter().map(|entry| (entry.cell, entry.reserved == 0 && Facing::from_number(entry.facing).is_some())), cancellation)?;
    valid_sparse(parts.iter().map(|entry| (entry.cell, true)), cancellation)?;
    Some(EditedSection { chunk_x: section.chunk_x, chunk_z: section.chunk_z, level: section.level, blocks, facings, parts })
}

fn valid_sparse(entries: impl Iterator<Item = (u16, bool)>, cancellation: &Cancellation) -> Option<()> {
    let mut previous = None;
    for (cell, valid) in entries {
        cancellation.check()?;
        if !valid || usize::from(cell) >= SIDE.pow(3) || previous.is_some_and(|before| before >= cell) { return None; }
        previous = Some(cell);
    }
    Some(())
}
