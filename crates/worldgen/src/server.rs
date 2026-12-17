//! Talking to the SpacetimeDB server as its owner: connect, sync the module
//! with its definitions, read the home world and palette, store sections.

use std::collections::{BTreeMap, BTreeSet, HashSet};
use std::process::Command;
use std::sync::{Arc, Mutex, mpsc};
use std::time::Duration;

use spacetimedb_sdk::{DbContext, Table};

use worldgen::generate::{GeneratedSection, Palette, SectionFacing, SectionPart};
use crate::module_bindings::*;

const WAIT: Duration = Duration::from_secs(30);
const GAME_CONFIG: &str = "Config/DefaultGame.ini";
/// The most chunk columns one `submit_columns` call carries: one journal window, stored in one transaction.
const COLUMNS_PER_CALL: usize = 16;
const BLOCKS_PER_SECTION: usize = (content::SECTION_BLOCKS * content::SECTION_BLOCKS * content::SECTION_BLOCKS) as usize;
type KnownColumns = Arc<Mutex<HashSet<(i32, i32)>>>;

/// The server address and database `connect` reached last, for owner SQL: client bindings leave private tables out,
/// so recovery reads the packed `generated_section` table through `spacetime sql` as the owner.
static CONNECTED: Mutex<Option<(String, String)>> = Mutex::new(None);

/// The server address and database name the game uses, from its config.
pub fn server_address() -> Result<(String, String), String> {
    let text = std::fs::read_to_string(GAME_CONFIG)
        .map_err(|err| format!("{GAME_CONFIG}: {err} (run worldgen from the repository root)"))?;
    let value = |key: &str| {
        text.lines()
            .find_map(|line| line.trim().strip_prefix(key)?.strip_prefix('='))
            .map(str::trim)
            .ok_or_else(|| format!("{GAME_CONFIG} has no {key}"))
    };
    Ok((format!("http://{}", value("ServerUri")?), value("DatabaseName")?.to_string()))
}

/// The token of the identity the SpacetimeDB CLI is logged in as. That
/// identity published the module, so the server treats it as its owner.
pub fn owner_token() -> Result<String, String> {
    let output = Command::new("spacetime")
        .args(["login", "show", "--token"])
        .output()
        .map_err(|err| format!("could not run the spacetime CLI: {err}"))?;
    String::from_utf8_lossy(&output.stdout)
        .lines()
        .find(|line| line.contains("auth token"))
        .and_then(|line| line.split_whitespace().last())
        .map(str::to_string)
        .ok_or_else(|| "could not read a token from `spacetime login show --token`, run `spacetime login` first".to_string())
}

pub fn connect(uri: &str, database: &str, token: String) -> Result<DbConnection, String> {
    let (sender, receiver) = mpsc::channel();
    let error_sender = sender.clone();
    let conn = DbConnection::builder()
        .with_uri(uri)
        .with_database_name(database)
        .with_token(Some(token))
        .on_connect(move |_, identity, _| drop(sender.send(Ok(identity))))
        .on_connect_error(move |_, err| drop(error_sender.send(Err(err.to_string()))))
        .build()
        .map_err(|err| format!("could not connect to {uri}: {err} (is `spacetime start` running?)"))?;
    conn.run_threaded();
    let identity = receiver.recv_timeout(WAIT).map_err(|_| format!("timed out connecting to {uri}"))??;
    println!("connected to {database} as {identity}");
    *CONNECTED.lock().expect("connection target lock poisoned") = Some((uri.to_string(), database.to_string()));
    Ok(conn)
}

/// `init` only runs on a database's first publish, so new block variants get
/// their palette numbers here.
pub fn sync_content(conn: &DbConnection) -> Result<(), String> {
    wait_for_reducer("sync_content", |done| conn.reducers.sync_content_then(move |_, result| drop(done.send(reducer_outcome(result)))))
}

/// Removes every stored section of the world, before rebuilding it from scratch.
pub fn clear_sections(conn: &DbConnection, world_id: u32) -> Result<(), String> {
    wait_for_reducer("clear_sections", |done| {
        conn.reducers.clear_sections_then(world_id, move |_, result| drop(done.send(reducer_outcome(result))))
    })
}

/// Records the spawn found in the map `seed` grows; the server refuses it once the map was replaced.
pub fn set_spawn(conn: &DbConnection, world_id: u32, seed: u64, (x, z): (i64, i64)) -> Result<(), String> {
    wait_for_reducer("set_spawn", |done| conn.reducers.set_spawn_then(world_id, seed, x, z, move |_, result| drop(done.send(reducer_outcome(result)))))
}

/// Calls a reducer through `call` and waits for the server's answer.
fn wait_for_reducer(
    name: &str,
    call: impl FnOnce(mpsc::Sender<Result<(), String>>) -> spacetimedb_sdk::Result<()>,
) -> Result<(), String> {
    let (done, answer) = mpsc::channel();
    call(done).map_err(|err| err.to_string())?;
    let outcome = answer.recv_timeout(WAIT).map_err(|_| format!("timed out waiting for {name}"))?;
    outcome.map_err(|message| format!("{name}: {message}"))
}

/// Loads the world and palette tables into the local cache.
pub fn subscribe(conn: &DbConnection) -> Result<(), String> {
    subscribe_queries(conn, vec!["SELECT * FROM world".into(), "SELECT * FROM block_palette".into()]).map(drop)
}

/// Loads who is online, where they are and their names, kept current from then on.
pub fn watch_players(conn: &DbConnection) -> Result<(), String> {
    let queries = ["player", "player_location"].map(|table| format!("SELECT * FROM {table}"));
    subscribe_queries(conn, queries.into()).map(drop)
}

/// Subscribes and waits until the rows are in the local cache. They stay until the handle unsubscribes.
fn subscribe_queries(conn: &DbConnection, queries: Vec<String>) -> Result<SubscriptionHandle, String> {
    let (sender, receiver) = mpsc::channel();
    let error_sender = sender.clone();
    let handle = conn.subscription_builder()
        .on_applied(move |_| drop(sender.send(Ok(()))))
        .on_error(move |_, err| drop(error_sender.send(Err(err.to_string()))))
        .subscribe(queries);
    receiver.recv_timeout(WAIT).map_err(|_| "timed out subscribing".to_string())??;
    Ok(handle)
}

/// The ID and seed of the world of this type.
pub fn find_world(conn: &DbConnection, world_type: &str) -> Result<(u32, u64), String> {
    conn.db
        .world()
        .iter()
        .find(|world| world.world_type == world_type)
        .map(|world| (world.id, world.seed))
        .ok_or_else(|| format!("the server has no '{world_type}' world"))
}

pub fn palette(conn: &DbConnection) -> Palette {
    Palette::new(conn.db.block_palette().iter().map(|row| (row.variant, row.number)))
}

pub struct OnlinePlayer {
    pub identity: String,
    pub moves: u32,
    /// Where the player last reported standing, in blocks (x east, z south).
    pub x: f64,
    pub z: f64,
}

/// The online players in the world, from the cache `watch_players` keeps current.
pub fn online_players(conn: &DbConnection, world_id: u32) -> Vec<OnlinePlayer> {
    conn.db.player().iter()
        .filter(|player| player.online)
        .filter_map(|player| conn.db.player_location().identity().find(&player.identity))
        .filter(|location| location.world_id == world_id)
        .map(|location| OnlinePlayer {
            identity: location.identity.to_hex().to_string(),
            moves: location.moves,
            x: location.x,
            z: location.z,
        })
        .collect()
}

pub struct PublishedWorld {
    pub content: content::Content,
    pub palette: Palette,
    pub palette_identity: Vec<(u16, String)>,
    pub world_id: u32,
    pub seed: u64,
    /// None until the spawn area of the world's map is stored (a new map has none).
    pub spawn: Option<(i64, i64)>,
    known_columns: KnownColumns,
}

impl PublishedWorld {
    pub fn spawn_chunk(&self) -> Result<(i32, i32), String> {
        let (x, z) = self.spawn.ok_or_else(|| format!("world {} has no stored spawn; generate its initial area first", self.world_id))?;
        let side = i64::from(content::SECTION_BLOCKS);
        Ok((x.div_euclid(side) as i32, z.div_euclid(side) as i32))
    }

    pub fn has_column(&self, position: (i32, i32)) -> bool {
        self.known_columns.lock().expect("column tracking lock poisoned").contains(&position)
    }
}

/// Reads the published content and existing home world without syncing or creating anything.
/// It knows the columns `watch_columns` loads.
pub fn published_world(conn: &DbConnection) -> Result<PublishedWorld, String> {
    subscribe_queries(conn, vec![
        "SELECT * FROM definition_file".into(),
        "SELECT * FROM block_palette".into(),
        "SELECT * FROM world".into(),
        "SELECT * FROM world_spawn".into(),
        "SELECT * FROM new_map".into(),
    ])?;
    let definitions = conn.db.definition_file();
    let files = definitions.iter().map(|row| (row.path, row.text));
    let content = content::parse_content(files).map_err(|err| format!("server definitions: {err}"))?;
    let (world_id, seed) = find_world(conn, content.home_world_type().id.as_str())?;
    let spawn = conn.db.world_spawn().iter().find(|row| row.world_id == world_id).map(|row| (row.x, row.z));
    let mut palette_identity: Vec<_> = conn.db.block_palette().iter().map(|row| (row.number, row.variant)).collect();
    palette_identity.sort();
    let world = PublishedWorld {
        content,
        palette: Palette::new(palette_identity.iter().map(|(number, variant)| (variant.clone(), *number))),
        palette_identity,
        world_id,
        seed,
        spawn,
        known_columns: Arc::new(Mutex::new(HashSet::new())),
    };
    track_columns(conn, &world);
    Ok(world)
}

/// Whether the map in `world` is no longer the world's: it has another seed, its old map is being
/// removed, or the spawn `world` knows is gone. `/newworld` removes the spawn even when it keeps the
/// seed, and only `set_spawn` puts one back, so a replacement cannot be missed. The server sends
/// these changes before it answers any write it then refused.
pub fn map_replaced(conn: &DbConnection, world: &PublishedWorld) -> bool {
    let seed_changed = conn.db.world().id().find(&world.world_id).is_none_or(|row| row.seed != world.seed);
    let spawn_gone = world.spawn.is_some() && conn.db.world_spawn().world_id().find(&world.world_id).is_none();
    seed_changed || spawn_gone || is_clearing(conn, world.world_id)
}

/// Whether the server is still removing the world's old map (`/newworld`): nothing new may be stored yet.
pub fn is_clearing(conn: &DbConnection, world_id: u32) -> bool {
    conn.db.new_map().world_id().find(&world_id).is_some_and(|row| row.clearing)
}

/// Receipts carry no block payloads. A map replacement creates a new tracking set.
fn track_columns(conn: &DbConnection, world: &PublishedWorld) {
    let world_id = world.world_id;
    let inserted = Arc::clone(&world.known_columns);
    conn.db.generated_column().on_insert(move |_, row| {
        if row.world_id == world_id {
            inserted.lock().expect("column tracking lock poisoned").insert((row.chunk_x, row.chunk_z));
        }
    });
    let legacy = Arc::clone(&world.known_columns);
    conn.db.section().on_insert(move |_, row| {
        if row.world_id == world_id && row.level == 0 {
            legacy.lock().expect("column tracking lock poisoned").insert((row.chunk_x, row.chunk_z));
        }
    });
}

/// Read-only discovery for one-off extension and dry-run commands: the generation receipts in the area, and the
/// bottom sections still in `section` (edited, or old land not packed yet). The moving follower uses scalar receipt
/// tiles instead.
pub fn watch_columns(conn: &DbConnection, world: &PublishedWorld, center: (i32, i32), radius: i32) -> Result<SubscriptionHandle, String> {
    let area = format!(
        "world_id = {} AND chunk_x >= {} AND chunk_x <= {} AND chunk_z >= {} AND chunk_z <= {}",
        world.world_id, center.0 - radius, center.0 + radius, center.1 - radius, center.1 + radius,
    );
    subscribe_queries(conn, vec![format!("SELECT * FROM generated_column WHERE {area}"), format!("SELECT * FROM section WHERE level = 0 AND {area}")])
}

pub fn watch_column_tile(conn: &DbConnection, world: &PublishedWorld, tile: (i32, i32)) -> Result<SubscriptionHandle, String> {
    let (x, z) = (tile.0 * 8, tile.1 * 8);
    let query = format!("SELECT * FROM generated_column WHERE world_id = {} AND chunk_x >= {x} AND chunk_x < {} AND chunk_z >= {z} AND chunk_z < {}", world.world_id, x + 8, z + 8);
    let handle = subscribe_queries(conn, vec![query])?;
    backfill_columns(conn, world, (x, z), 8)?;
    Ok(handle)
}

fn backfill_columns(conn: &DbConnection, world: &PublishedWorld, min: (i32, i32), side: u8) -> Result<(), String> {
    wait_for_reducer("backfill_generated_columns", |done| {
        conn.reducers.backfill_generated_columns_then(world.world_id, world.seed, min.0, min.1, side, move |_, result| drop(done.send(reducer_outcome(result))))
    })
}

/// Reads every level of one column for recovery, refusing any player-edited row: the old unpacked rows still in
/// `section`, and the packed rows of the private `generated_section` through owner SQL.
pub fn column_sections(
    conn: &DbConnection,
    world_id: u32,
    position: (i32, i32),
) -> Result<Vec<GeneratedSection>, String> {
    let column = format!("world_id = {world_id} AND chunk_x = {} AND chunk_z = {}", position.0, position.1);
    subscribe_queries(conn, vec![format!("SELECT * FROM section WHERE {column}")])?;
    let mut sections = conn.db.section().iter()
        .filter(|row| row.world_id == world_id && (row.chunk_x, row.chunk_z) == position)
        .map(|row| {
            if row.edited {
                return Err(format!("column {position:?} level {} is player-edited; journal retained without world writes", row.level));
            }
            let parts = row.parts.iter().map(|entry| SectionPart { cell: entry.cell, part: entry.part }).collect();
            let facings = row.facings.iter().map(|entry| SectionFacing { cell: entry.cell, facing: content_facing(&entry.facing) }).collect();
            Ok(GeneratedSection { chunk_x: row.chunk_x, chunk_z: row.chunk_z, level: row.level, blocks: row.blocks, parts, facings })
        })
        .collect::<Result<Vec<_>, String>>()?;
    for row in owner_rows(&format!("SELECT level, packed, parts FROM generated_section WHERE {column}"))? {
        sections.push(packed_row(&row, position).map_err(|err| format!("column {position:?}: {err}"))?);
    }
    Ok(sections)
}

/// One `[level, packed, parts]` row of owner SQL as a generated section.
fn packed_row(row: &serde_json::Value, (chunk_x, chunk_z): (i32, i32)) -> Result<GeneratedSection, String> {
    let level = row.get(0).and_then(serde_json::Value::as_u64).and_then(|level| u8::try_from(level).ok()).ok_or("a stored level is not a number")?;
    let hex = row.get(1).and_then(serde_json::Value::as_str).ok_or("stored packed blocks are not hex")?;
    let packed = (0..hex.len()).step_by(2)
        .map(|at| hex.get(at..at + 2).and_then(|pair| u8::from_str_radix(pair, 16).ok()))
        .collect::<Option<Vec<u8>>>()
        .ok_or("stored packed blocks are not hex")?;
    let cells = sections::unpack_with_facings(&packed, BLOCKS_PER_SECTION).map_err(|err| format!("level {level}: {err}"))?;
    let facings = cells.facings.into_iter().map(|(cell, facing)| SectionFacing { cell, facing: content::Facing::from_number(facing).expect("packing checks facing numbers") }).collect();
    let parts = row.get(2).and_then(serde_json::Value::as_array).ok_or("stored parts are not a list")?
        .iter()
        .map(|entry| {
            let field = |index| entry.get(index).and_then(serde_json::Value::as_u64).and_then(|value| u16::try_from(value).ok());
            Some(SectionPart { cell: field(0)?, part: field(1)? })
        })
        .collect::<Option<Vec<_>>>()
        .ok_or("a stored part is not two numbers")?;
    Ok(GeneratedSection { chunk_x, chunk_z, level, blocks: cells.blocks, parts, facings })
}

fn content_facing(facing: &Facing) -> content::Facing {
    content::Facing::ALL[*facing as usize]
}

pub fn database_facing(facing: content::Facing) -> Facing {
    const ALL: [Facing; 6] = [Facing::Up, Facing::Down, Facing::North, Facing::East, Facing::South, Facing::West];
    ALL[usize::from(facing.number())]
}

pub fn generated_positions(world_id: u32, half_chunks: i32) -> Result<Vec<(i32, i32)>, String> {
    let mut positions = BTreeSet::new();
    for (stripe, first) in (-half_chunks..half_chunks).step_by(64).enumerate() {
        let end = (first + 64).min(half_chunks);
        let query = format!("SELECT chunk_x, chunk_z FROM generated_section WHERE world_id = {world_id} AND chunk_x >= {first} AND chunk_x < {end}");
        for row in owner_rows(&query)? { positions.insert(stored_position(&row)?); }
        if stripe % 32 == 0 { println!("orientation discovery: x < {end}, {} stored columns", positions.len()); }
    }
    Ok(positions.into_iter().collect())
}

fn stored_position(row: &serde_json::Value) -> Result<(i32, i32), String> {
    let coordinate = |axis| row.get(axis).and_then(serde_json::Value::as_i64).and_then(|value| i32::try_from(value).ok());
    coordinate(0).zip(coordinate(1)).ok_or_else(|| "a generated section has invalid coordinates".into())
}

pub fn orient_generated(conn: &DbConnection, world_id: u32, seed: u64, patches: Vec<GeneratedOrientation>) -> Result<(), String> {
    if patches.is_empty() { return Ok(()); }
    send_orientations(conn, world_id, seed, patches.clone(), false)?;
    send_orientations(conn, world_id, seed, patches, true)
}

fn send_orientations(conn: &DbConnection, world_id: u32, seed: u64, patches: Vec<GeneratedOrientation>, check_only: bool) -> Result<(), String> {
    let (sender, receiver) = mpsc::channel();
    conn.reducers.orient_generated_then(world_id, seed, patches, check_only, move |_, result| drop(sender.send(reducer_outcome(result))))
        .map_err(|err| err.to_string())?;
    receiver.recv_timeout(WAIT).map_err(|_| "timed out waiting for orientation patches".to_string())?
}

/// The rows of one query run by `spacetime sql` as the server owner (the CLI's login), on the database `connect`
/// reached: private tables included.
fn owner_rows(query: &str) -> Result<Vec<serde_json::Value>, String> {
    let (uri, database) = CONNECTED.lock().expect("connection target lock poisoned").clone().ok_or("owner SQL needs a connection first")?;
    let output = Command::new("spacetime")
        .args(["sql", "--no-config", "--server", &uri, "--format", "json", &database, query])
        .output()
        .map_err(|err| format!("could not run the spacetime CLI: {err}"))?;
    if !output.status.success() {
        return Err(format!("spacetime sql failed: {}", String::from_utf8_lossy(&output.stderr).trim()));
    }
    let tables: serde_json::Value = serde_json::from_slice(&output.stdout).map_err(|err| format!("spacetime sql answered: {err}"))?;
    tables.get(0).and_then(|table| table.get("rows")).and_then(serde_json::Value::as_array).cloned().ok_or_else(|| "spacetime sql answered no rows list".to_string())
}

/// Sends the sections packed (`sections::pack`), up to `COLUMNS_PER_CALL` chunk columns per call, and waits until the
/// server has answered every call. A call stores all of its columns or none. They are land of the map `seed` grows:
/// the server refuses them once the map was replaced.
pub fn submit_sections(conn: &DbConnection, world_id: u32, seed: u64, generated: Vec<GeneratedSection>) -> Result<(), String> {
    let mut columns = by_column(generated).into_iter().peekable();
    let (sender, receiver) = mpsc::channel();
    let mut calls = 0;
    while columns.peek().is_some() {
        let batch: Vec<ColumnSections> = columns.by_ref().take(COLUMNS_PER_CALL).collect();
        let first = (batch[0].chunk_x, batch[0].chunk_z);
        let sender = sender.clone();
        conn.reducers
            .submit_columns_then(world_id, seed, batch, move |_, result| drop(sender.send((first, reducer_outcome(result)))))
            .map_err(|err| err.to_string())?;
        calls += 1;
    }
    let mut refused = 0;
    for _ in 0..calls {
        let (first, outcome) = receiver.recv_timeout(WAIT).map_err(|_| "timed out waiting for the server".to_string())?;
        if let Err(message) = outcome {
            refused += 1;
            eprintln!("columns from {first:?} refused: {message}");
        }
    }
    if refused > 0 {
        return Err(format!("the server refused {refused} of {calls} calls"));
    }
    Ok(())
}

fn by_column(generated: Vec<GeneratedSection>) -> Vec<ColumnSections> {
    let mut columns: BTreeMap<_, Vec<_>> = BTreeMap::new();
    for section in generated {
        let column = columns.entry((section.chunk_x, section.chunk_z)).or_default();
        let parts = section.parts.into_iter().map(|entry| CellPart { cell: entry.cell, part: entry.part }).collect();
        let facings: Vec<_> = section.facings.iter().map(|entry| (entry.cell, entry.facing.number())).collect();
        column.push(PackedSection { level: section.level, packed: sections::pack_with_facings(&section.blocks, &facings), parts });
    }
    columns.into_iter().map(|((chunk_x, chunk_z), sections)| ColumnSections { chunk_x, chunk_z, sections }).collect()
}

fn reducer_outcome<E: std::fmt::Display>(result: Result<Result<(), String>, E>) -> Result<(), String> {
    result.map_err(|err| err.to_string())?
}
