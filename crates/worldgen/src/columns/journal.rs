//! Durable bounded windows. Recovery validates every column before sending missing levels.
mod format;
use std::{fs::{self, File}, io::{Read, Write}, path::{Path, PathBuf}, time::{Duration, Instant}};
use worldgen::generate::GeneratedSection;
use crate::{module_bindings::DbConnection, server};
use format::PendingColumn;

const DIRECTORY: &str = "Saved/Worldgen";
const PENDING: &str = "pending-columns.bin";
const LEGACY: &str = "pending-column.bin";
const MAGIC: &[u8; 8] = b"VTWGEXT3";
pub(super) const WINDOW_COLUMNS: usize = 16;
const MAX_BYTES: usize = 12 + WINDOW_COLUMNS * (4 + format::MAX_BYTES);
type Column = ((i32, i32), Vec<GeneratedSection>);

pub(super) struct Identity {
    pub world_id: u32,
    pub seed: u64,
    pub palette: Vec<(u16, String)>,
}
impl From<&server::PublishedWorld> for Identity {
    fn from(world: &server::PublishedWorld) -> Self {
        Self { world_id: world.world_id, seed: world.seed, palette: world.palette_identity.clone() }
    }
}
pub(super) trait Transport {
    fn existing(&self, position: (i32, i32)) -> Result<Vec<GeneratedSection>, String>;
    fn submit(&self, sections: Vec<GeneratedSection>) -> Result<(), String>;
}
struct Server<'a> { conn: &'a DbConnection, world: &'a server::PublishedWorld }
impl Transport for Server<'_> {
    fn existing(&self, position: (i32, i32)) -> Result<Vec<GeneratedSection>, String> {
        server::column_sections(self.conn, self.world.world_id, position)
    }
    fn submit(&self, sections: Vec<GeneratedSection>) -> Result<(), String> {
        server::submit_sections(self.conn, self.world.world_id, self.world.seed, sections)
    }
}

pub(super) struct Journal { directory: PathBuf }
impl Journal {
    pub(super) fn new(directory: impl AsRef<Path>) -> Self { Self { directory: directory.as_ref().into() } }
    pub(super) fn submit(&self, identity: &Identity, columns: Vec<Column>, transport: &impl Transport) -> Result<(Duration, Duration), String> {
        let started = Instant::now();
        let pending: Vec<_> = columns.into_iter().map(|(position, sections)| PendingColumn {
            world_id: identity.world_id, seed: identity.seed, palette: identity.palette.clone(), position, sections,
        }).collect();
        self.save(&pending)?;
        let journal_time = started.elapsed();
        let started = Instant::now();
        transport.submit(pending.into_iter().flat_map(|column| column.sections).collect())?;
        let confirmed_time = started.elapsed();
        self.clear(&self.directory.join(PENDING))?;
        Ok((journal_time, confirmed_time))
    }
    pub(super) fn resume(&self, identity: &Identity, dry_run: bool, transport: &impl Transport) -> Result<(), String> {
        let Some((path, pending)) = self.load()? else { return Ok(()); };
        println!("pending journal {}: {} columns", path.display(), pending.len());
        let stale = previous_map(&pending, identity);
        if stale {
            println!("pending journal belongs to a previous map seed");
            return if dry_run { Ok(()) } else { self.clear(&path) };
        }
        for column in &pending { column.check_identity(identity)?; }
        if dry_run { return Ok(()); }
        self.recover(&path, pending, transport)
    }
    fn recover(&self, path: &Path, pending: Vec<PendingColumn>, transport: &impl Transport) -> Result<(), String> {
        let missing = pending.into_iter().map(|column| {
            let existing = transport.existing(column.position)?;
            column.missing_sections(existing)
        }).collect::<Result<Vec<_>, String>>()?;
        let missing: Vec<_> = missing.into_iter().flatten().collect();
        if !missing.is_empty() { transport.submit(missing)?; }
        self.clear(path)
    }
    fn load(&self) -> Result<Option<(PathBuf, Vec<PendingColumn>)>, String> {
        let path = pending_path(&self.directory)?;
        let Some(bytes) = read_pending(&path)? else { return Ok(None); };
        let columns = if path.ends_with(LEGACY) { vec![format::decode(&bytes)?] } else { decode_window(&bytes)? };
        Ok(Some((path, columns)))
    }
    fn save(&self, columns: &[PendingColumn]) -> Result<(), String> {
        let bytes = encode_window(columns)?;
        if self.directory.join(PENDING).exists() || self.directory.join(LEGACY).exists() {
            return Err("a pending worldgen journal exists; resume it before submitting new columns".into());
        }
        fs::create_dir_all(&self.directory).map_err(|e| e.to_string())?;
        let temporary = self.directory.join("pending-columns.tmp");
        let mut file = File::create(&temporary).map_err(|e| e.to_string())?;
        file.write_all(&bytes).and_then(|_| file.sync_all()).map_err(|e| e.to_string())?;
        drop(file);
        fs::rename(&temporary, self.directory.join(PENDING)).map_err(|e| e.to_string())
    }
    fn clear(&self, path: &Path) -> Result<(), String> {
        fs::remove_file(path).map_err(|e| format!("{}: {e}; journal retained; retry compares stored payloads", path.display()))
    }
}

fn previous_map(pending: &[PendingColumn], identity: &Identity) -> bool {
    pending.iter().all(|column| column.world_id == identity.world_id && column.seed != identity.seed)
}
fn pending_path(directory: &Path) -> Result<PathBuf, String> {
    let current = directory.join(PENDING);
    let legacy = directory.join(LEGACY);
    if current.exists() && legacy.exists() { return Err("both legacy and window journals exist; retained without writes".into()); }
    Ok(if legacy.exists() { legacy } else { current })
}
fn read_pending(path: &Path) -> Result<Option<Vec<u8>>, String> {
    let file = match File::open(path) {
        Ok(file) => file,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(None),
        Err(error) => return Err(format!("{}: {error}", path.display())),
    };
    let mut bytes = Vec::new();
    file.take(MAX_BYTES as u64 + 1).read_to_end(&mut bytes).map_err(|e| e.to_string())?;
    if bytes.len() > MAX_BYTES { return Err("pending journal exceeds size limit; retained".into()); }
    Ok(Some(bytes))
}

fn encode_window(columns: &[PendingColumn]) -> Result<Vec<u8>, String> {
    if columns.is_empty() || columns.len() > WINDOW_COLUMNS { return Err(format!("pending window must contain 1..{WINDOW_COLUMNS} columns")); }
    let mut bytes = MAGIC.to_vec(); bytes.extend((columns.len() as u32).to_le_bytes());
    for column in columns {
        let record = format::encode(column)?;
        bytes.extend((record.len() as u32).to_le_bytes()); bytes.extend(record);
    }
    Ok(bytes)
}
fn decode_window(bytes: &[u8]) -> Result<Vec<PendingColumn>, String> {
    if bytes.get(..8) != Some(MAGIC.as_slice()) { return Err("unrecognized window journal format".into()); }
    let mut remaining = &bytes[8..];
    let count = take_length(&mut remaining)?;
    if !(1..=WINDOW_COLUMNS).contains(&count) { return Err("invalid pending window size".into()); }
    let mut columns = Vec::new();
    for _ in 0..count {
        let length = take_length(&mut remaining)?;
        let record = remaining.get(..length).ok_or("truncated pending window")?;
        columns.push(format::decode(record)?); remaining = &remaining[length..];
    }
    if !remaining.is_empty() { return Err("unexpected trailing window journal data".into()); }
    Ok(columns)
}
fn take_length(bytes: &mut &[u8]) -> Result<usize, String> {
    let length = bytes.get(..4).ok_or("truncated pending window length")?;
    let value = u32::from_le_bytes(length.try_into().map_err(|_| "invalid length")?) as usize;
    *bytes = &bytes[4..]; Ok(value)
}
pub fn resume(conn: &DbConnection, world: &server::PublishedWorld, dry_run: bool) -> Result<(), String> {
    Journal::new(DIRECTORY).resume(&world.into(), dry_run, &Server { conn, world })
}
pub(super) fn submit(conn: &DbConnection, world: &server::PublishedWorld, columns: Vec<Column>) -> Result<(Duration, Duration), String> {
    Journal::new(DIRECTORY).submit(&world.into(), columns, &Server { conn, world })
}
