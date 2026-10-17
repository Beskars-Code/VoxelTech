//! The area around a map's spawn: a plain `worldgen` run stores it, and so does `--follow` when
//! the world gets a new map (`/newworld`).

use std::time::Instant;

use rayon::prelude::*;

use crate::{module_bindings::DbConnection, server};
use worldgen::generate::{GeneratedSection, WorldPlan};

/// Chunks around spawn a plain run stores when it is not told how many.
pub const RADIUS: i32 = 6;

/// Finds spawn in the map `seed` grows (the seed `plan` was made with), generates the chunks
/// within `radius` chunks of it on every CPU core, stores them, then records the spawn and returns it.
pub fn store_area(conn: &DbConnection, plan: &WorldPlan, (world_id, seed): (u32, u64), radius: i32) -> Result<(i64, i64), String> {
    let spawn = plan.find_spawn();
    println!("spawn at x={}, z={}", spawn.0, spawn.1);

    let started = Instant::now();
    let side = i64::from(content::SECTION_BLOCKS);
    let (spawn_x, spawn_z) = (spawn.0.div_euclid(side) as i32, spawn.1.div_euclid(side) as i32);
    let chunks: Vec<(i32, i32)> = (-radius..=radius)
        .flat_map(|z| (-radius..=radius).map(move |x| (spawn_x + x, spawn_z + z)))
        .filter(|&(x, z)| plan.contains_chunk(x, z))
        .collect();
    let sections: Vec<GeneratedSection> = chunks.par_iter().flat_map_iter(|&(x, z)| plan.generate_chunk(x, z)).collect();
    println!("generated {} sections in {} chunks (seed {seed}) in {:.2?}", sections.len(), chunks.len(), started.elapsed());

    let count = sections.len();
    let started = Instant::now();
    server::submit_sections(conn, world_id, seed, sections)?;
    println!("stored {count} sections in {:.2?}", started.elapsed());
    // Last, so a game watching the server places its player only once the ground at spawn is all there.
    server::set_spawn(conn, world_id, seed, spawn)?;
    Ok(spawn)
}
