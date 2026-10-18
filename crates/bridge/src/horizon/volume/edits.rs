//! Replace generated contributions over each authoritative section's complete footprint, including air.

use content::Facing;

use super::super::cancel::Cancellation;
use super::reduction::Contributions;
use super::{BlockState, EditedSection, Footprint, Run, SIDE, append};

struct Intersection {
    min: [i64; 2],
    max: [i64; 2],
    heights: [i32; 2],
}

pub(super) fn apply(
    contributions: &mut Contributions,
    baseline: &[Vec<Run>],
    footprint: Footprint,
    sections: &[EditedSection<'_>],
    height: i32,
    cancellation: &Cancellation,
) -> Option<()> {
    for section in sections {
        cancellation.check()?;
        let Some(overlap) = intersection(section, footprint, height) else { continue };
        let area = ((overlap.max[0] - overlap.min[0]) * (overlap.max[1] - overlap.min[1])) as u64;
        for probe in baseline { contributions.subtract(probe, overlap.heights, area)?; }
        add_columns(contributions, section, &overlap, baseline.len() as u64, cancellation)?;
    }
    Some(())
}

fn intersection(section: &EditedSection<'_>, footprint: Footprint, height: i32) -> Option<Intersection> {
    let origin = [i64::from(section.chunk_x) * SIDE as i64, i64::from(section.chunk_z) * SIDE as i64];
    let min = std::array::from_fn(|axis| origin[axis].max(footprint.min[axis]));
    let max = std::array::from_fn(|axis| (origin[axis] + SIDE as i64).min(footprint.max[axis]));
    let bottom = section.level * SIDE as i32;
    let heights = [bottom, (bottom + SIDE as i32).min(height)];
    if min[0] >= max[0] || min[1] >= max[1] || heights[0] >= heights[1] { return None; }
    Some(Intersection { min, max, heights })
}

fn add_columns(
    contributions: &mut Contributions,
    section: &EditedSection<'_>,
    overlap: &Intersection,
    weight: u64,
    cancellation: &Cancellation,
) -> Option<()> {
    for z in overlap.min[1]..overlap.max[1] {
        for x in overlap.min[0]..overlap.max[0] {
            cancellation.check()?;
            contributions.add(column(section, x, z, overlap.heights), weight, cancellation)?;
        }
    }
    Some(())
}

fn column(section: &EditedSection<'_>, x: i64, z: i64, [bottom, top]: [i32; 2]) -> Vec<Run> {
    let local_x = (x - i64::from(section.chunk_x) * SIDE as i64) as usize;
    let local_z = (z - i64::from(section.chunk_z) * SIDE as i64) as usize;
    let section_bottom = section.level * SIDE as i32;
    let mut runs = Vec::new();
    for y in bottom..top {
        let cell = local_x + SIDE * (local_z + SIDE * (y - section_bottom) as usize);
        append(&mut runs, y, y + 1, state(section, cell));
    }
    runs
}

fn state(section: &EditedSection<'_>, cell: usize) -> BlockState {
    let number = section.blocks[cell];
    if number == 0 { return BlockState::AIR; }
    let cell = cell as u16;
    let facing = section.facings.binary_search_by_key(&cell, |entry| entry.cell)
        .map_or(Facing::Up, |index| Facing::from_number(section.facings[index].facing).expect("boundary checked facing"));
    let part = section.parts.binary_search_by_key(&cell, |entry| entry.cell)
        .map_or(0, |index| section.parts[index].part);
    BlockState { number, part, facing }
}
