//! Patches generated log axes without replacing stored blocks, parts or edits.

use std::time::Instant;

use rayon::prelude::*;
use spacetimedb_sdk::DbContext;
use worldgen::generate::{GeneratedSection, WorldPlan};

use crate::module_bindings::{GeneratedOrientation, OrientedCell};
use crate::{USAGE, server};

pub fn run(args: Vec<String>) -> Result<(), String> {
    if args.iter().any(|arg| !matches!(arg.as_str(), "--orient-generated" | "--dry-run")) { return Err(USAGE.into()); }
    let dry_run = args.iter().any(|arg| arg == "--dry-run");
    let (uri, database) = server::server_address()?;
    let conn = server::connect(&uri, &database, server::owner_token()?)?;
    let world = server::published_world(&conn)?;
    let half_chunks = (world.content.home_world_type().size / content::SECTION_BLOCKS / 2) as i32;
    let positions = server::generated_positions(world.world_id, half_chunks)?;
    let plan = WorldPlan::new(&world.content, world.content.home_world_type(), world.seed, &world.palette)?;
    migrate(&conn, &world, &plan, &positions, dry_run)?;
    conn.disconnect().map_err(|err| err.to_string())
}

fn migrate(conn: &crate::module_bindings::DbConnection, world: &server::PublishedWorld, plan: &WorldPlan, positions: &[(i32, i32)], dry_run: bool) -> Result<(), String> {
    let started = Instant::now();
    let mut cells = 0;
    for (batch, positions) in positions.chunks(16).enumerate() {
        if server::map_replaced(conn, world) { return Err("map changed during orientation migration".into()); }
        let sections: Vec<_> = positions.par_iter().flat_map_iter(|&(x, z)| plan.generate_chunk(x, z)).collect();
        let patches = patches(sections);
        cells += patches.iter().map(|patch| patch.cells.len()).sum::<usize>();
        if !dry_run { server::orient_generated(conn, world.world_id, world.seed, patches)?; }
        if batch % 64 == 0 { println!("orientation: {} columns, {cells} candidate cells, {:.1?}", batch * 16 + positions.len(), started.elapsed()); }
    }
    println!("orientation {}: {} stored columns, {cells} candidate cells, {:.1?}", if dry_run { "dry run" } else { "complete" }, positions.len(), started.elapsed());
    Ok(())
}

fn patches(sections: Vec<GeneratedSection>) -> Vec<GeneratedOrientation> {
    let mut patches = Vec::new();
    for section in sections {
        if section.facings.is_empty() { continue; }
        let cells = section.facings.into_iter().map(|entry| OrientedCell {
            cell: entry.cell, number: section.blocks[usize::from(entry.cell)], facing: server::database_facing(entry.facing),
        }).collect();
        patches.push(GeneratedOrientation { chunk_x: section.chunk_x, chunk_z: section.chunk_z, level: section.level, cells });
    }
    patches
}
