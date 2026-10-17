//! Extends the stored spawn area using only published server content. Known columns are preserved.

use std::time::Instant;

use spacetimedb_sdk::DbContext;

use crate::{USAGE, columns, module_bindings::DbConnection, server};
use worldgen::generate::WorldPlan;

struct Options {
    radius: i32,
    dry_run: bool,
}

pub fn run(args: Vec<String>) -> Result<(), String> {
    let options = parse_options(args)?;
    let (uri, database) = server::server_address()?;
    let conn = server::connect(&uri, &database, server::owner_token()?)?;
    let outcome = extend_world(&conn, &options);
    let disconnected = conn.disconnect().map_err(|err| err.to_string());
    outcome.and(disconnected)
}

fn parse_options(args: Vec<String>) -> Result<Options, String> {
    let mut options = Options { radius: 6, dry_run: false };
    let mut args = args.into_iter();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--extend" => {}
            "--radius" => options.radius = columns::parse_radius(args.next(), 16)?,
            "--dry-run" => options.dry_run = true,
            _ => return Err(format!("unsupported --extend option '{arg}'; --rebuild and --definitions are not allowed\n{USAGE}")),
        }
    }
    Ok(options)
}

fn extend_world(conn: &DbConnection, options: &Options) -> Result<(), String> {
    let world = server::published_world(conn)?;
    let spawn = world.spawn_chunk()?;
    server::watch_columns(conn, &world, spawn, options.radius)?;
    columns::journal::resume(conn, &world, options.dry_run)?;
    let (missing, skipped) = missing_columns(&world, spawn, options.radius);
    println!("world {} (seed {}), stored spawn in chunk {spawn:?}, radius {} chunks", world.world_id, world.seed, options.radius);
    println!("extension plan: {} missing columns, {skipped} known columns preserved", missing.len());
    if options.dry_run {
        println!("dry run: no generation or world writes");
        return Ok(());
    }
    if missing.is_empty() {
        return Ok(());
    }
    generate_missing(conn, &world, &missing)
}

fn generate_missing(conn: &DbConnection, world: &server::PublishedWorld, missing: &[(i32, i32)]) -> Result<(), String> {
    println!("exclusive generation required: no other world writer, generator, or module publish may run concurrently");
    let plan = WorldPlan::new(&world.content, world.content.home_world_type(), world.seed, &world.palette)?;
    let started = Instant::now();
    let (mut stored_columns, mut stored_sections) = (0, 0);
    for batch in missing.chunks(columns::BATCH_COLUMNS) {
        let (new_columns, new_sections) = columns::store(conn, &plan, world, batch)?;
        stored_columns += new_columns;
        stored_sections += new_sections;
        println!("stored {stored_sections} sections in {stored_columns} new columns so far");
    }
    println!("extended {stored_columns} columns with {stored_sections} sections in {:.2?}; {} columns skipped after recheck", started.elapsed(), missing.len() - stored_columns);
    Ok(())
}

fn missing_columns(world: &server::PublishedWorld, spawn: (i32, i32), radius: i32) -> (Vec<(i32, i32)>, usize) {
    let area = columns::area(world, spawn, radius);
    let total = area.len();
    let missing: Vec<_> = area.into_iter().filter(|&position| !world.has_column(position)).collect();
    let skipped = total - missing.len();
    (missing, skipped)
}
