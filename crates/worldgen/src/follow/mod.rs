//! Keeps generating the missing columns around every online player, nearest first, so the
//! world grows wherever players go. Runs until stopped; known columns are never regenerated.
//! When the world gets a new map (`/newworld`), it starts over on it from its spawn area.

mod control;

use std::collections::hash_map::Entry;
use std::collections::{HashMap, HashSet};
use std::thread;
use std::time::{Duration, Instant};

use spacetimedb_sdk::{DbContext, SubscriptionHandle as _};

use crate::{USAGE, columns, module_bindings::{DbConnection, SubscriptionHandle}, server, spawn};
use worldgen::generate::WorldPlan;
use control::Control;

/// How long to wait before looking again when every player is covered.
const IDLE: Duration = Duration::from_millis(250);
const DEFAULT_FOLLOW_RADIUS: i32 = 26;

type Chunk = (i32, i32);

struct Player {
    name: String,
    chunk: Chunk,
}

/// Follows players map after map, on a new connection for each, so nothing cached about an old
/// map (its sections, the columns known) carries over to the next.
pub fn run(args: Vec<String>) -> Result<(), String> {
    let radius = parse_options(args)?;
    let Some(_control) = Control::acquire()? else {
        println!("follower paused; resume with Tools/worldgen/manage.ps1 resume");
        return Ok(());
    };
    let (uri, database) = server::server_address()?;
    while !Control::pause_requested()? {
        let conn = server::connect(&uri, &database, server::owner_token()?)?;
        let outcome = follow(&conn, radius);
        let disconnected = conn.disconnect().map_err(|err| err.to_string());
        outcome.and(disconnected)?;
    }
    println!("follower paused after completing its write batch");
    Ok(())
}

fn parse_options(args: Vec<String>) -> Result<i32, String> {
    let mut radius = DEFAULT_FOLLOW_RADIUS;
    let mut args = args.into_iter();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--follow" => {}
            "--radius" => radius = columns::parse_radius(args.next(), DEFAULT_FOLLOW_RADIUS)?,
            _ => return Err(format!("unsupported --follow option '{arg}'\n{USAGE}")),
        }
    }
    Ok(radius)
}

/// Follows players on the world's current map. Returns when the map is replaced, which includes a
/// write the server refused because it was replaced meanwhile, or once the server has removed an
/// old map; fails when the connection or a write fails.
fn follow(conn: &DbConnection, radius: i32) -> Result<(), String> {
    if Control::pause_requested()? {
        return Ok(());
    }
    let mut world = server::published_world(conn)?;
    if server::is_clearing(conn, world.world_id) {
        return wait_for_clearing(conn, world.world_id);
    }
    match follow_map(conn, &mut world, radius) {
        Err(_) if server::map_replaced(conn, &world) => Ok(()),
        outcome => outcome,
    }
}

/// Waits while the server removes the world's old map in batches; then `run` starts over on the new one.
fn wait_for_clearing(conn: &DbConnection, world_id: u32) -> Result<(), String> {
    println!("world {world_id} is removing its old map; the new one is built once that is done");
    while server::is_clearing(conn, world_id) {
        if Control::pause_requested()? {
            return Ok(());
        }
        if !conn.is_active() {
            return Err("lost the connection to the server".into());
        }
        thread::sleep(IDLE);
    }
    Ok(())
}

fn prepare_plan(conn: &DbConnection, world: &mut server::PublishedWorld) -> Result<Option<WorldPlan>, String> {
    columns::journal::resume(conn, world, false)?;
    if Control::pause_requested()? {
        return Ok(None);
    }
    let plan = WorldPlan::new(&world.content, world.content.home_world_type(), world.seed, &world.palette)?;
    if Control::pause_requested()? {
        return Ok(None);
    }
    if world.spawn.is_none() {
        println!("world {} has no spawn yet (a new map, seed {}): storing its spawn area first", world.world_id, world.seed);
        world.spawn = Some(spawn::store_area(conn, &plan, (world.world_id, world.seed), spawn::RADIUS)?);
    }
    Ok(Some(plan))
}

fn follow_map(conn: &DbConnection, world: &mut server::PublishedWorld, radius: i32) -> Result<(), String> {
    let Some(plan) = prepare_plan(conn, world)? else { return Ok(()) };
    server::watch_players(conn)?;
    println!("following online players in world {} (seed {}), radius {radius} chunks; pause with Tools/worldgen/manage.ps1 pause", world.world_id, world.seed);
    println!("no other worldgen run or module publish may run while this one does");
    let mut windows = HashMap::new();
    let mut reported = None;
    while conn.is_active() && !Control::pause_requested()? {
        if server::map_replaced(conn, world) {
            println!("world {} has a new map: starting over", world.world_id);
            return Ok(());
        }
        let players = players_in(conn, world.world_id);
        watch_windows(conn, world, &mut windows, &players, radius)?;
        let batch = nearest_missing(world, &players, radius);
        if !batch.is_empty() {
            store(conn, &plan, world, &batch)?;
            reported = None;
            continue;
        }
        report_coverage(&mut reported, players.len());
        thread::sleep(IDLE);
    }
    paused_or_disconnected()
}

fn report_coverage(reported: &mut Option<usize>, players: usize) {
    if *reported == Some(players) { return }
    println!("all {players} online players covered");
    *reported = Some(players);
}

fn paused_or_disconnected() -> Result<(), String> {
    if Control::pause_requested()? {
        return Ok(());
    }
    Err("lost the connection to the server".into())
}

fn players_in(conn: &DbConnection, world_id: u32) -> Vec<Player> {
    let side = f64::from(content::SECTION_BLOCKS);
    server::online_players(conn, world_id).into_iter()
        .map(|player| Player { chunk: ((player.x / side).floor() as i32, (player.z / side).floor() as i32), name: player.name })
        .collect()
}

/// Keeps one column subscription per chunk a player stands in, dropping those nobody stands in anymore.
fn watch_windows(
    conn: &DbConnection,
    world: &server::PublishedWorld,
    windows: &mut HashMap<Chunk, SubscriptionHandle>,
    players: &[Player],
    radius: i32,
) -> Result<(), String> {
    let centers: HashSet<Chunk> = players.iter().map(|player| player.chunk).collect();
    for (_, handle) in windows.extract_if(|center, _| !centers.contains(center)) {
        handle.unsubscribe().map_err(|err| err.to_string())?;
    }
    for center in centers {
        if let Entry::Vacant(entry) = windows.entry(center) {
            entry.insert(server::watch_columns(conn, world, center, radius)?);
        }
    }
    Ok(())
}

/// Up to one batch of missing columns, nearest to a player first, each with the name of that player.
fn nearest_missing<'a>(world: &server::PublishedWorld, players: &'a [Player], radius: i32) -> Vec<(Chunk, &'a str)> {
    let mut candidates: Vec<(i64, Chunk, &str)> = players.iter()
        .flat_map(|player| {
            columns::area(world, player.chunk, radius).into_iter()
                .filter(|&column| !world.has_column(column))
                .map(move |column| (squared_distance(column, player.chunk), column, player.name.as_str()))
        })
        .collect();
    candidates.sort_unstable();
    let mut seen = HashSet::new();
    candidates.into_iter()
        .filter(|&(_, column, _)| seen.insert(column))
        .take(columns::BATCH_COLUMNS)
        .map(|(_, column, name)| (column, name))
        .collect()
}

fn squared_distance(a: Chunk, b: Chunk) -> i64 {
    let (dx, dz) = (i64::from(a.0 - b.0), i64::from(a.1 - b.1));
    dx * dx + dz * dz
}

fn store(conn: &DbConnection, plan: &WorldPlan, world: &server::PublishedWorld, batch: &[(Chunk, &str)]) -> Result<(), String> {
    let started = Instant::now();
    let positions: Vec<Chunk> = batch.iter().map(|&(column, _)| column).collect();
    let (stored_columns, stored_sections) = columns::store(conn, plan, world, &positions)?;
    let mut names: Vec<&str> = batch.iter().map(|&(_, name)| name).collect();
    names.sort_unstable();
    names.dedup();
    println!("stored {stored_columns} columns ({stored_sections} sections) near {} in {:.2?}", names.join(", "), started.elapsed());
    Ok(())
}
