//! worldgen: generates the home world's land on every CPU core (never on the
//! database thread, Rule 3) and stores it on the server: the area around
//! spawn, more of it (`--extend`), or, left running, the land around every
//! online player as they move (`--follow`).
//! Run it from the repository root while `spacetime start` is running.

mod columns;
mod extend;
mod follow;
mod module_bindings;
mod server;

use std::path::PathBuf;
use std::process::ExitCode;
use std::time::Instant;

use rayon::prelude::*;
use spacetimedb_sdk::DbContext;

use worldgen::generate::{GeneratedSection, WorldPlan};

const USAGE: &str = "usage: worldgen [--radius <chunks>] [--definitions <dir>] [--rebuild]
       worldgen --extend [--radius <chunks>] [--dry-run]
       worldgen --follow [--radius <chunks>]

Finds spawn, generates the chunks within <radius> chunks of it (default 6), and stores them.
--rebuild first removes every stored section of the world (after the terrain definition changed).
--extend reads the published server definitions and existing spawn, and skips known columns.
--extend accepts radius 0..16 and cannot be combined with --rebuild or --definitions.
Interrupted columns resume from Saved/Worldgen/pending-column.bin before starting new columns.
--dry-run only reports the extension plan and pending journal; it never resumes or writes either.
A real extension requires no other world writer, generator, or module publish.
--follow keeps running: it generates the missing columns within <radius> chunks (0..26, default 26)
of every online player, nearest first, from the published server definitions, like --extend.
Run it from the repository root, with `spacetime start` running.";

struct Options {
    radius: i32,
    definitions_dir: PathBuf,
    rebuild: bool,
}

fn main() -> ExitCode {
    match run_command(std::env::args().skip(1).collect()) {
        Ok(()) => ExitCode::SUCCESS,
        Err(message) => {
            eprintln!("{message}");
            ExitCode::FAILURE
        }
    }
}

fn run_command(args: Vec<String>) -> Result<(), String> {
    if args.iter().any(|arg| arg == "--extend") {
        return extend::run(args);
    }
    if args.iter().any(|arg| arg == "--follow") {
        return follow::run(args);
    }
    parse_options(args).and_then(|options| run(&options))
}

fn parse_options(args: Vec<String>) -> Result<Options, String> {
    let mut options = Options { radius: 6, definitions_dir: "definitions".into(), rebuild: false };
    let mut args = args.into_iter();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--radius" => options.radius = args.next().ok_or(USAGE)?.parse().map_err(|_| USAGE)?,
            "--definitions" => options.definitions_dir = args.next().ok_or(USAGE)?.into(),
            "--rebuild" => options.rebuild = true,
            _ => return Err(USAGE.to_string()),
        }
    }
    Ok(options)
}

fn run(options: &Options) -> Result<(), String> {
    let content = content::load_content(&options.definitions_dir).map_err(|err| err.to_string())?;
    let (uri, database) = server::server_address()?;
    let conn = server::connect(&uri, &database, server::owner_token()?)?;
    server::sync_content(&conn)?;
    server::subscribe(&conn)?;
    let world_type = content.home_world_type();
    let (world_id, seed) = server::find_world(&conn, world_type.id.as_str())?;
    let plan = WorldPlan::new(&content, world_type, seed, &server::palette(&conn))?;
    if options.rebuild {
        server::clear_sections(&conn, world_id)?;
    }
    let spawn = plan.find_spawn();
    println!("spawn at x={}, z={}", spawn.0, spawn.1);

    let started = Instant::now();
    let side = i64::from(content::SECTION_BLOCKS);
    let (spawn_x, spawn_z) = (spawn.0.div_euclid(side) as i32, spawn.1.div_euclid(side) as i32);
    let chunks: Vec<(i32, i32)> = (-options.radius..=options.radius)
        .flat_map(|z| (-options.radius..=options.radius).map(move |x| (spawn_x + x, spawn_z + z)))
        .filter(|&(x, z)| plan.contains_chunk(x, z))
        .collect();
    let sections: Vec<GeneratedSection> = chunks.par_iter().flat_map_iter(|&(x, z)| plan.generate_chunk(x, z)).collect();
    println!(
        "generated {} sections in {} chunks of {} (seed {seed}) in {:.2?}",
        sections.len(),
        chunks.len(),
        world_type.id,
        started.elapsed()
    );

    let count = sections.len();
    let started = Instant::now();
    server::submit_sections(&conn, world_id, sections)?;
    println!("stored {count} sections in {:.2?}", started.elapsed());
    // Last, so a game watching the server places its player only once the ground at spawn is all there.
    server::set_spawn(&conn, world_id, spawn)?;
    conn.disconnect().map_err(|err| err.to_string())
}
