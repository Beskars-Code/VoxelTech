//! Keeps generating the missing columns around every online player, nearest first, so the
//! world grows wherever players go. Runs until stopped; known columns are never regenerated.
//! When the world gets a new map (`/newworld`), it starts over on it from its spawn area.

mod control;
mod priority;

use std::collections::{HashMap, HashSet};
use std::thread;
use std::time::{Duration, Instant};

use spacetimedb_sdk::{DbContext, SubscriptionHandle as _};

use crate::{USAGE, columns, module_bindings::{DbConnection, SubscriptionHandle}, server, spawn};
use worldgen::generate::WorldPlan;
use control::Control;
use priority::{Chunk, Player};

/// How long to wait before looking again when every player is covered.
const IDLE: Duration = Duration::from_millis(250);
const DEFAULT_FOLLOW_RADIUS: i32 = 26;

#[derive(Default)]
struct FollowState {
    windows: HashMap<Chunk, SubscriptionHandle>,
    samples: HashMap<String, priority::Sample>,
    prepared: Option<columns::GeneratedBatch>,
    reported: Option<usize>,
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
    let mut state = FollowState::default();
    while conn.is_active() && !Control::pause_requested()? {
        if server::map_replaced(conn, world) {
            println!("world {} has a new map: starting over", world.world_id);
            return Ok(());
        }
        if !follow_step(conn, world, &plan, radius, &mut state)? { return Ok(()); }
    }
    paused_or_disconnected()
}

fn follow_step(conn: &DbConnection, world: &server::PublishedWorld, plan: &WorldPlan, radius: i32, state: &mut FollowState) -> Result<bool, String> {
    let players = priority::players(conn, world.world_id, &mut state.samples);
    watch_windows(conn, world, &mut state.windows, &players, radius)?;
    let available = state.windows.keys().copied().collect();
    let current = state.prepared.take().filter(|batch| !batch.columns.is_empty()).unwrap_or_else(|| {
        columns::generate(plan, &priority::next(world, &players, radius, &HashSet::new(), &available))
    });
    if current.columns.is_empty() {
        if priority::tiles(world, &players, radius).iter().any(|tile| !state.windows.contains_key(tile)) { return Ok(true); }
        report_coverage(&mut state.reported, players.len());
        thread::sleep(IDLE);
        return Ok(true);
    }
    if Control::pause_requested()? || server::map_replaced(conn, world) { return Ok(false); }
    let excluded = current.columns.iter().map(|(position, _)| *position).collect();
    let next = priority::next(world, &players, radius, &excluded, &available);
    state.prepared = Some(write_while_generating(conn, world, plan, current, &next)?);
    state.reported = None;
    Ok(true)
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

/// Apply newly needed tiles before removing old subscriptions. Crossing one chunk
/// no longer replays the entire area's bottom-section payloads.
fn watch_windows(
    conn: &DbConnection,
    world: &server::PublishedWorld,
    windows: &mut HashMap<Chunk, SubscriptionHandle>,
    players: &[Player],
    radius: i32,
) -> Result<(), String> {
    let wanted = priority::tiles(world, players, radius);
    let mut missing: Vec<_> = wanted.iter().copied().filter(|tile| !windows.contains_key(tile)).collect();
    missing.sort_unstable_by_key(|tile| players.iter().map(|player| {
        let (dx, dz) = (i64::from(tile.0 * 8 + 4 - player.chunk.0), i64::from(tile.1 * 8 + 4 - player.chunk.1));
        dx * dx + dz * dz
    }).min().unwrap_or(0));
    for tile in missing.into_iter().take(2) {
        if Control::pause_requested()? { break; }
        windows.insert(tile, server::watch_column_tile(conn, world, tile)?);
    }
    for (_, handle) in windows.extract_if(|tile, _| !wanted.contains(tile)) {
        handle.unsubscribe().map_err(|err| err.to_string())?;
    }
    Ok(())
}

fn write_while_generating(
    conn: &DbConnection, world: &server::PublishedWorld, plan: &WorldPlan,
    current: columns::GeneratedBatch, next: &[Chunk],
) -> Result<columns::GeneratedBatch, String> {
    let started = Instant::now();
    thread::scope(|scope| {
        let generating = scope.spawn(|| columns::generate(plan, next));
        let stored = columns::store_generated(conn, world, current);
        let generated = generating.join().map_err(|_| "world generation worker panicked".to_string())?;
        let (columns, sections) = stored?;
        println!("stored {columns} columns ({sections} sections) with next generation overlapped in {:.2?}", started.elapsed());
        Ok(generated)
    })
}
