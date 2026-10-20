//! Compatible per-column payload codec, also nested inside bounded window journals.
use std::collections::HashSet;
use worldgen::generate::{GeneratedSection, SectionFacing, SectionPart};
use super::Identity;
const MAGIC: &[u8; 8] = b"VTWGEXT4";
const LEGACY_MAGIC: &[u8; 8] = b"VTWGEXT2";
pub(super) const MAX_BYTES: usize = 512 * 1024;
const BLOCKS_PER_SECTION: usize = (content::SECTION_BLOCKS * content::SECTION_BLOCKS * content::SECTION_BLOCKS) as usize;
pub(super) struct PendingColumn {
    pub(super) world_id: u32,
    pub(super) seed: u64,
    pub(super) palette: Vec<(u16, String)>,
    pub(super) position: (i32, i32),
    pub(super) sections: Vec<GeneratedSection>,
}

impl PendingColumn {
    pub(super) fn check_identity(&self, world: &Identity) -> Result<(), String> {
        if self.world_id != world.world_id || self.seed != world.seed || self.palette != world.palette {
            return Err(format!("pending worldgen journal: server world, seed, or palette changed; journal retained without world writes"));
        }
        Ok(())
    }

    pub(super) fn missing_sections(self, existing: Vec<GeneratedSection>) -> Result<Vec<GeneratedSection>, String> {
        let mut levels = HashSet::new();
        for section in existing {
            if !levels.insert(section.level) {
                return Err(format!("pending worldgen journal: duplicate stored level {} in column {:?}; journal retained", section.level, self.position));
            }
            let planned = self.sections.iter().find(|planned| planned.level == section.level)
                .ok_or_else(|| format!("pending worldgen journal: unplanned stored level {} in column {:?}; journal retained", section.level, self.position))?;
            if section.blocks != planned.blocks || sorted(&section.parts) != sorted(&planned.parts) || sorted_facings(&section.facings) != sorted_facings(&planned.facings) {
                return Err(format!("pending worldgen journal: stored level {} in column {:?} differs from the pending payload; journal retained without world writes", section.level, self.position));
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
        let parts: usize = self.sections.iter().map(|section| 8 + section.parts.len() * 4 + section.facings.len() * 3).sum();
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

fn sorted_facings(facings: &[SectionFacing]) -> Vec<SectionFacing> {
    let mut facings = facings.to_vec();
    facings.sort_unstable_by_key(|entry| entry.cell);
    facings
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

pub(super) fn encode(pending: &PendingColumn) -> Result<Vec<u8>, String> {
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
        write_length(&mut bytes, section.facings.len())?;
        for entry in &section.facings {
            bytes.extend_from_slice(&entry.cell.to_le_bytes());
            bytes.push(entry.facing.number());
        }
    }
    Ok(bytes)
}

fn write_length(bytes: &mut Vec<u8>, length: usize) -> Result<(), String> {
    let length = u32::try_from(length).map_err(|_| "journal length exceeds u32".to_string())?;
    bytes.extend_from_slice(&length.to_le_bytes());
    Ok(())
}

pub(super) fn decode(bytes: &[u8]) -> Result<PendingColumn, String> {
    let mut input = Decoder { remaining: bytes };
    let oriented = match input.bytes(MAGIC.len())? {
        header if header == MAGIC => true,
        header if header == LEGACY_MAGIC => false,
        _ => return Err("unrecognized journal format".into()),
    };
    let world_id = u32::from_le_bytes(input.number()?);
    let seed = u64::from_le_bytes(input.number()?);
    let position = (i32::from_le_bytes(input.number()?), i32::from_le_bytes(input.number()?));
    let palette_count = u32::from_le_bytes(input.number()?);
    let palette = (0..palette_count).map(|_| input.palette_entry()).collect::<Result<_, _>>()?;
    let section_count = u32::from_le_bytes(input.number()?);
    let sections = (0..section_count).map(|_| input.section(position, oriented)).collect::<Result<_, _>>()?;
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

    fn section(&mut self, (chunk_x, chunk_z): (i32, i32), oriented: bool) -> Result<GeneratedSection, String> {
        let level = self.bytes(1)?[0];
        let blocks = self.bytes(BLOCKS_PER_SECTION * 2)?.as_chunks::<2>().0.iter()
            .copied().map(u16::from_le_bytes).collect();
        let count = u32::from_le_bytes(self.number()?);
        let parts = (0..count)
            .map(|_| Ok(SectionPart { cell: u16::from_le_bytes(self.number()?), part: u16::from_le_bytes(self.number()?) }))
            .collect::<Result<_, String>>()?;
        let facings = if oriented { self.facings()? } else { Vec::new() };
        Ok(GeneratedSection { chunk_x, chunk_z, level, blocks, parts, facings })
    }

    fn facings(&mut self) -> Result<Vec<SectionFacing>, String> {
        let count = u32::from_le_bytes(self.number()?);
        (0..count).map(|_| {
            let cell = u16::from_le_bytes(self.number()?);
            let facing = content::Facing::from_number(self.bytes(1)?[0]).ok_or("invalid journal facing")?;
            if usize::from(cell) >= BLOCKS_PER_SECTION { return Err("invalid journal facing cell".into()); }
            Ok(SectionFacing { cell, facing })
        }).collect()
    }
}
