//! Filling chunk columns the server does not have yet, for `--extend` and `--follow`.
//! Each column goes through the journal, so an interrupted run resumes it.

pub mod journal;
#[cfg(test)]
mod journal_tests;

use rayon::prelude::*;
use std::time::{Duration, Instant};

use crate::{USAGE, module_bindings::DbConnection, server};
use worldgen::generate::{GeneratedSection, WorldPlan};

pub const BATCH_COLUMNS: usize = 16;

pub struct GeneratedBatch {
    pub columns: Vec<((i32, i32), Vec<GeneratedSection>)>,
    pub generation_time: Duration,
}

pub fn generate(plan: &WorldPlan, positions: &[(i32, i32)]) -> GeneratedBatch {
    let started = Instant::now();
    let columns = positions.par_iter().map(|&position| (position, plan.generate_chunk(position.0, position.1))).collect();
    GeneratedBatch { columns, generation_time: started.elapsed() }
}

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
    store_generated(conn, world, generate(plan, columns))
}

pub fn store_generated(conn: &DbConnection, world: &server::PublishedWorld, generated: GeneratedBatch) -> Result<(usize, usize), String> {
    let generation_time = generated.generation_time;
    let (mut journal_time, mut confirmed_time) = (Duration::ZERO, Duration::ZERO);
    let (mut stored_columns, mut stored_sections) = (0, 0);
    let missing: Vec<_> = generated.columns.into_iter().filter(|(position, _)| !world.has_column(*position)).collect();
    let mut remaining = missing.into_iter();
    loop {
        let window: Vec<_> = remaining.by_ref().take(journal::WINDOW_COLUMNS).collect();
        if window.is_empty() { break; }
        stored_columns += window.len();
        stored_sections += window.iter().map(|(_, sections)| sections.len()).sum::<usize>();
        let (journal, confirmed) = journal::submit(conn, world, window)?;
        journal_time += journal;
        confirmed_time += confirmed;
    }
    println!("worldgen phases: generation {generation_time:.2?}, durable journal {journal_time:.2?}, confirmed writes {confirmed_time:.2?}, window {}", journal::WINDOW_COLUMNS);
    Ok((stored_columns, stored_sections))
}
