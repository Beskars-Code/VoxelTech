//! One durable pending column. Recovery compares stored payloads before filling missing levels.

use std::collections::HashSet;
use std::fs::{self, File};
use std::io::{Read, Write};
use std::path::Path;

use crate::{module_bindings::DbConnection, server};
use worldgen::generate::{GeneratedSection, SectionPart};

const DIRECTORY: &str = "Saved/Worldgen";
const PENDING: &str = "Saved/Worldgen/pending-column.bin";
const TEMPORARY: &str = "Saved/Worldgen/pending-column.tmp";
const MAGIC: &[u8; 8] = b"VTWGEXT2";
const MAX_BYTES: usize = 512 * 1024;
const BLOCKS_PER_SECTION: usize = (content::SECTION_BLOCKS * content::SECTION_BLOCKS * content::SECTION_BLOCKS) as usize;

struct PendingColumn {
    world_id: u32,
    seed: u64,
    palette: Vec<(u16, String)>,
    position: (i32, i32),
    sections: Vec<GeneratedSection>,
}

/// A dry run only reads and reports the journal. Real recovery runs before new columns are planned.
pub fn resume(conn: &DbConnection, world: &server::PublishedWorld, dry_run: bool) -> Result<(), String> {
    let Some(pending) = load()? else { return Ok(()); };
    println!("pending journal {PENDING}: column {:?}, {} sections", pending.position, pending.sections.len());
    if pending.world_id == world.world_id && pending.seed != world.seed {
        let action = if dry_run { "a real run drops it" } else { "dropping it" };
        println!("the pending column is land of seed {}, but the map was replaced (seed {}) and the server refuses old land: {action}", pending.seed, world.seed);
        return if dry_run { Ok(()) } else { clear() };
    }
    pending.check_identity(world)?;
    if dry_run {
        println!("dry run: pending column retained without resuming or writing the journal");
        return Ok(());
    }
    println!("resuming pending column; no other world writer, generator, or module publish may run concurrently");
    let existing = server::column_sections(conn, world.world_id, pending.position)?;
    let missing = pending.missing_sections(existing)?;
    println!("resuming {} missing section levels", missing.len());
    server::submit_sections(conn, world.world_id, world.seed, missing)?;
    clear()
}

/// The exclusive-writer precondition is required: the current reducer cannot reserve a column atomically.
pub(super) fn submit(
    conn: &DbConnection,
    world: &server::PublishedWorld,
    position: (i32, i32),
    sections: Vec<GeneratedSection>,
) -> Result<bool, String> {
    if world.has_column(position) {
        return Ok(false);
    }
    if sections.is_empty() {
        return Ok(true);
    }
    let pending = PendingColumn {
        world_id: world.world_id,
        seed: world.seed,
        palette: world.palette_identity.clone(),
        position,
        sections,
    };
    save(&pending)?;
    if world.has_column(position) {
        clear()?;
        return Ok(false);
    }
    server::submit_sections(conn, world.world_id, world.seed, pending.sections)?;
    clear()?;
    Ok(true)
}

impl PendingColumn {
    fn check_identity(&self, world: &server::PublishedWorld) -> Result<(), String> {
        if self.world_id != world.world_id || self.seed != world.seed || self.palette != world.palette_identity {
            return Err(format!("{PENDING}: server world, seed, or palette changed; journal retained without world writes"));
        }
        Ok(())
    }

    fn missing_sections(self, existing: Vec<GeneratedSection>) -> Result<Vec<GeneratedSection>, String> {
        let mut levels = HashSet::new();
        for section in existing {
            if !levels.insert(section.level) {
                return Err(format!("{PENDING}: duplicate stored level {} in column {:?}; journal retained", section.level, self.position));
            }
            let planned = self.sections.iter().find(|planned| planned.level == section.level)
                .ok_or_else(|| format!("{PENDING}: unplanned stored level {} in column {:?}; journal retained", section.level, self.position))?;
            if section.blocks != planned.blocks || sorted(&section.parts) != sorted(&planned.parts) {
                return Err(format!("{PENDING}: stored level {} in column {:?} differs from the pending payload; journal retained without world writes", section.level, self.position));
            }
        }
        Ok(self.sections.into_iter().filter(|section| !levels.contains(&section.level)).collect())
    }

    fn validate(&self) -> Result<(), String> {
        self.check_size()?;
        let mut levels = HashSet::new();
        for section in &self.sections {
            check_section(section, self.position)?;
            if !levels.insert(section.level) {
                return Err("pending column contains duplicate levels".into());
            }
        }
        Ok(())
    }

    fn check_size(&self) -> Result<(), String> {
        let parts: usize = self.sections.iter().map(|section| 4 + section.parts.len() * 4).sum();
        let payload = self.sections.len().saturating_mul(1 + BLOCKS_PER_SECTION * 2).saturating_add(parts);
        let palette = self.palette.iter().fold(0usize, |size, (_, variant)| size.saturating_add(6).saturating_add(variant.len()));
        if 36usize.saturating_add(payload).saturating_add(palette) > MAX_BYTES {
            return Err(format!("pending column exceeds the {MAX_BYTES}-byte journal limit; no column submitted"));
        }
        Ok(())
    }
}

/// A section's parts in cell order, so two lists holding the same parts compare equal.
fn sorted(parts: &[SectionPart]) -> Vec<SectionPart> {
    let mut parts = parts.to_vec();
    parts.sort_unstable();
    parts
}

fn check_section(section: &GeneratedSection, position: (i32, i32)) -> Result<(), String> {
    if (section.chunk_x, section.chunk_z) != position || section.blocks.len() != BLOCKS_PER_SECTION {
        return Err("invalid section position or payload length in pending column".into());
    }
    if section.blocks.iter().all(|&block| block == 0) {
        return Err("pending column contains an all-air section".into());
    }
    Ok(())
}

fn load() -> Result<Option<PendingColumn>, String> {
    let file = match File::open(PENDING) {
        Ok(file) => file,
        Err(err) if err.kind() == std::io::ErrorKind::NotFound => return Ok(None),
        Err(err) => return Err(format!("{PENDING}: {err}")),
    };
    let mut bytes = Vec::new();
    file.take(MAX_BYTES as u64 + 1).read_to_end(&mut bytes).map_err(|err| format!("{PENDING}: {err}"))?;
    if bytes.len() > MAX_BYTES {
        return Err(format!("{PENDING}: exceeds the {MAX_BYTES}-byte journal limit"));
    }
    decode(&bytes).map(Some).map_err(|err| format!("{PENDING}: {err}; journal retained without world writes"))
}

fn save(pending: &PendingColumn) -> Result<(), String> {
    let bytes = encode(pending)?;
    if Path::new(PENDING).try_exists().map_err(|err| format!("{PENDING}: {err}"))? {
        return Err(format!("{PENDING} already exists; recover it before starting another column"));
    }
    fs::create_dir_all(DIRECTORY).map_err(|err| format!("{DIRECTORY}: {err}"))?;
    let mut file = File::create(TEMPORARY).map_err(|err| format!("{TEMPORARY}: {err}"))?;
    file.write_all(&bytes).and_then(|()| file.sync_all()).map_err(|err| format!("{TEMPORARY}: {err}"))?;
    drop(file);
    fs::rename(TEMPORARY, PENDING).map_err(|err| format!("could not commit {PENDING}: {err}"))
}

fn clear() -> Result<(), String> {
    fs::remove_file(PENDING).map_err(|err| format!("column acknowledged, but could not remove {PENDING}: {err}; retry will compare the stored payload"))
}

fn encode(pending: &PendingColumn) -> Result<Vec<u8>, String> {
    pending.validate()?;
    let mut bytes = Vec::new();
    bytes.extend_from_slice(MAGIC);
    bytes.extend_from_slice(&pending.world_id.to_le_bytes());
    bytes.extend_from_slice(&pending.seed.to_le_bytes());
    bytes.extend_from_slice(&pending.position.0.to_le_bytes());
    bytes.extend_from_slice(&pending.position.1.to_le_bytes());
    write_length(&mut bytes, pending.palette.len())?;
    for (number, variant) in &pending.palette {
        bytes.extend_from_slice(&number.to_le_bytes());
        write_length(&mut bytes, variant.len())?;
        bytes.extend_from_slice(variant.as_bytes());
    }
    write_length(&mut bytes, pending.sections.len())?;
    for section in &pending.sections {
        bytes.push(section.level);
        bytes.extend(section.blocks.iter().flat_map(|block| block.to_le_bytes()));
        write_length(&mut bytes, section.parts.len())?;
        for part in &section.parts {
            bytes.extend_from_slice(&part.cell.to_le_bytes());
            bytes.extend_from_slice(&part.part.to_le_bytes());
        }
    }
    Ok(bytes)
}

fn write_length(bytes: &mut Vec<u8>, length: usize) -> Result<(), String> {
    let length = u32::try_from(length).map_err(|_| "journal length exceeds u32".to_string())?;
    bytes.extend_from_slice(&length.to_le_bytes());
    Ok(())
}

fn decode(bytes: &[u8]) -> Result<PendingColumn, String> {
    let mut input = Decoder { remaining: bytes };
    if input.bytes(MAGIC.len())? != MAGIC {
        return Err("unrecognized journal format".into());
    }
    let world_id = u32::from_le_bytes(input.number()?);
    let seed = u64::from_le_bytes(input.number()?);
    let position = (i32::from_le_bytes(input.number()?), i32::from_le_bytes(input.number()?));
    let palette_count = u32::from_le_bytes(input.number()?);
    let palette = (0..palette_count).map(|_| input.palette_entry()).collect::<Result<_, _>>()?;
    let section_count = u32::from_le_bytes(input.number()?);
    let sections = (0..section_count).map(|_| input.section(position)).collect::<Result<_, _>>()?;
    if !input.remaining.is_empty() {
        return Err("unexpected trailing journal data".into());
    }
    let pending = PendingColumn { world_id, seed, palette, position, sections };
    pending.validate()?;
    Ok(pending)
}

struct Decoder<'a> {
    remaining: &'a [u8],
}

impl<'a> Decoder<'a> {
    fn bytes(&mut self, count: usize) -> Result<&'a [u8], String> {
        let bytes = self.remaining.get(..count).ok_or_else(|| "truncated journal".to_string())?;
        self.remaining = &self.remaining[count..];
        Ok(bytes)
    }

    fn number<const N: usize>(&mut self) -> Result<[u8; N], String> {
        self.bytes(N)?.try_into().map_err(|_| "invalid journal number".to_string())
    }

    fn palette_entry(&mut self) -> Result<(u16, String), String> {
        let number = u16::from_le_bytes(self.number()?);
        let length = u32::from_le_bytes(self.number()?) as usize;
        let variant = String::from_utf8(self.bytes(length)?.to_vec()).map_err(|err| format!("invalid journal palette entry: {err}"))?;
        Ok((number, variant))
    }

    fn section(&mut self, (chunk_x, chunk_z): (i32, i32)) -> Result<GeneratedSection, String> {
        let level = self.bytes(1)?[0];
        let blocks = self.bytes(BLOCKS_PER_SECTION * 2)?.as_chunks::<2>().0.iter()
            .copied().map(u16::from_le_bytes).collect();
        let count = u32::from_le_bytes(self.number()?);
        let parts = (0..count)
            .map(|_| Ok(SectionPart { cell: u16::from_le_bytes(self.number()?), part: u16::from_le_bytes(self.number()?) }))
            .collect::<Result<_, String>>()?;
        Ok(GeneratedSection { chunk_x, chunk_z, level, blocks, parts })
    }
}
