//! Filling chunk columns the server does not have yet, for `--extend` and `--follow`.
//! Each column goes through the journal, so an interrupted run resumes it.

pub mod journal;

use rayon::prelude::*;

use crate::{USAGE, module_bindings::DbConnection, server};
use worldgen::generate::WorldPlan;

pub const BATCH_COLUMNS: usize = 16;

pub fn parse_radius(value: Option<String>, max_radius: i32) -> Result<i32, String> {
    let radius = value.ok_or(USAGE)?.parse::<i32>().map_err(|_| USAGE)?;
    if !(0..=max_radius).contains(&radius) {
        return Err(format!("--radius must be from 0 to {max_radius} chunks"));
    }
    Ok(radius)
}

/// The columns within `radius` chunks of `center`, inside the world border.
pub fn area(world: &server::PublishedWorld, center: (i32, i32), radius: i32) -> Vec<(i32, i32)> {
    let half = (world.content.home_world_type().size / content::SECTION_BLOCKS / 2) as i32;
    let min = ((center.0 - radius).max(-half), (center.1 - radius).max(-half));
    let max = ((center.0 + radius).min(half - 1), (center.1 + radius).min(half - 1));
    (min.1..=max.1).flat_map(|z| (min.0..=max.0).map(move |x| (x, z))).collect()
}

/// Generates the columns on every CPU core, then stores those the server still lacks.
/// Returns how many columns and sections it stored.
pub fn store(conn: &DbConnection, plan: &WorldPlan, world: &server::PublishedWorld, columns: &[(i32, i32)]) -> Result<(usize, usize), String> {
    let generated: Vec<_> = columns.par_iter().map(|&position| (position, plan.generate_chunk(position.0, position.1))).collect();
    let (mut stored_columns, mut stored_sections) = (0, 0);
    for (position, sections) in generated {
        let count = sections.len();
        if journal::submit(conn, world, position, sections)? {
            stored_columns += 1;
            stored_sections += count;
        }
    }
    Ok((stored_columns, stored_sections))
}
