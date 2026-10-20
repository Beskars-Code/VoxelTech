//! worldgen: generates the home world's land on every CPU core (never on the
//! database thread, Rule 3) and stores it on the server: the area around
//! spawn, more of it (`--extend`), or, left running, the land around every
//! online player as they move (`--follow`).
//! Run it from the repository root while `spacetime start` is running.

mod columns;
mod extend;
mod follow;
mod module_bindings;
mod orientation;
mod server;
mod spawn;
mod storage_benchmark;

use std::path::PathBuf;
use std::process::ExitCode;

use spacetimedb_sdk::DbContext;

use worldgen::generate::WorldPlan;

const USAGE: &str = "usage: worldgen [--radius <chunks>] [--definitions <dir>] [--rebuild]
       worldgen --extend [--radius <chunks>] [--dry-run]
       worldgen --follow [--radius <chunks>]
       worldgen --orient-generated [--dry-run]

Finds spawn, generates the chunks within <radius> chunks of it (default 6), and stores them.
--rebuild first removes every stored section of the world (after the terrain definition changed).
--extend reads the published server definitions and existing spawn, and skips known columns.
--extend accepts radius 0..16 and cannot be combined with --rebuild or --definitions.
Interrupted windows resume from Saved/Worldgen/pending-columns.bin before starting new columns.
Legacy pending-column.bin journals are also recovered. Each durable window queues at most 16 column calls.
--dry-run only reports the extension plan and pending journal; it never resumes or writes either.
A real extension requires no other world writer, generator, or module publish.
--follow keeps running: it generates the missing columns within <radius> chunks (0..26, default 26)
of every online player, nearest first, from the published server definitions, like --extend.
When the world has no spawn, or gets a new map (/newworld), it first stores the spawn area like a plain run.
Only one follower may run per project. Tools/worldgen/manage.ps1 pause requests a stop after the current
write batch; resume clears the persistent maintenance pause. This also applies to manual --follow runs.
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
    if args.iter().any(|arg| arg == "--orient-generated") {
        return orientation::run(args);
    }
    if args.iter().any(|arg| arg == "--benchmark-storage") {
        return storage_benchmark::run(args);
    }
    if args.iter().any(|arg| arg == "--extend") {
        return extend::run(args);
    }
    if args.iter().any(|arg| arg == "--follow") {
        return follow::run(args);
    }
    parse_options(args).and_then(|options| run(&options))
}

fn parse_options(args: Vec<String>) -> Result<Options, String> {
    let mut options = Options { radius: spawn::RADIUS, definitions_dir: "definitions".into(), rebuild: false };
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
    spawn::store_area(&conn, &plan, (world_id, seed), options.radius)?;
    conn.disconnect().map_err(|err| err.to_string())
}
