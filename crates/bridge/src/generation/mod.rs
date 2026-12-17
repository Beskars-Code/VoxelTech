//! Exact detailed columns and the immutable plan shared with far terrain.

use std::ffi::{CString, c_char};
use std::ptr;
use std::sync::{Arc, Mutex};

use content::Content;
use worldgen::generate::{GeneratedSection, Palette, WorldPlan};

use crate::VtTerrain;

pub(crate) struct Source {
    pub(crate) content: Content,
    pub(crate) entries: Vec<(u16, String)>,
    palette: Palette,
    cached: Mutex<Option<(u64, Arc<WorldPlan>)>>,
}

impl Source {
    pub(crate) fn new(content: Content, entries: Vec<(u16, String)>) -> Self {
        let palette = Palette::new(entries.iter().map(|(number, name)| (name.clone(), *number)));
        Self { content, entries, palette, cached: Mutex::new(None) }
    }

    pub(crate) fn plan(&self, seed: u64) -> Result<Arc<WorldPlan>, String> {
        let mut cached = self.cached.lock().map_err(|_| "world generator lock poisoned")?;
        if let Some((_, plan)) = cached.as_ref().filter(|(known, _)| *known == seed) { return Ok(Arc::clone(plan)); }
        let plan = Arc::new(WorldPlan::new(&self.content, self.content.home_world_type(), seed, &self.palette)?);
        *cached = Some((seed, Arc::clone(&plan)));
        Ok(plan)
    }
}

pub struct VtWorldGenerator {
    plan: Arc<WorldPlan>,
    info: VtWorldGeneratorInfo,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct VtWorldGeneratorInfo { half_size: i32, height: i32, sea_level: i32 }

#[repr(C)]
pub struct VtGeneratedPart { cell: u16, part: u16 }

#[repr(C)]
pub struct VtGeneratedFacing { cell: u16, facing: u8 }

#[repr(C)]
pub struct VtGeneratedSection {
    level: u8,
    blocks: *const u16,
    parts: *const VtGeneratedPart,
    part_count: usize,
    facings: *const VtGeneratedFacing,
    facing_count: usize,
}

#[repr(C)]
pub struct VtGeneratedColumn {
    sections: *const VtGeneratedSection,
    section_count: usize,
    owner: *mut Column,
}

struct Column {
    sections: Vec<GeneratedSection>,
    parts: Vec<Vec<VtGeneratedPart>>,
    facings: Vec<Vec<VtGeneratedFacing>>,
    raw: Vec<VtGeneratedSection>,
}

impl Column {
    fn new(sections: Vec<GeneratedSection>) -> Box<Self> {
        let parts: Vec<Vec<_>> = sections.iter().map(|section| section.parts.iter().map(|part| VtGeneratedPart { cell: part.cell, part: part.part }).collect()).collect();
        let facings: Vec<Vec<_>> = sections.iter().map(|section| section.facings.iter().map(|entry| VtGeneratedFacing { cell: entry.cell, facing: entry.facing.number() }).collect()).collect();
        let mut column = Box::new(Self { sections, parts, facings, raw: Vec::new() });
        column.raw = column.sections.iter().zip(&column.parts).zip(&column.facings).map(|((section, parts), facings)| VtGeneratedSection {
            level: section.level, blocks: section.blocks.as_ptr(), parts: parts.as_ptr(), part_count: parts.len(),
            facings: facings.as_ptr(), facing_count: facings.len(),
        }).collect();
        column
    }
}

/// # Safety
/// `terrain` is live; `error` is writable. Construction may build the drainage plan.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_world_generator_new(terrain: *const VtTerrain, seed: u64, error: *mut *mut c_char) -> *mut VtWorldGenerator {
    let source = &unsafe { &*terrain }.generation;
    match source.plan(seed) {
        Ok(plan) => {
            let world = source.content.home_world_type();
            let info = VtWorldGeneratorInfo { half_size: (world.size / 2) as i32, height: world.height as i32, sea_level: world.sea_level as i32 };
            Box::into_raw(Box::new(VtWorldGenerator { plan, info }))
        }
        Err(reason) => {
            unsafe { *error = CString::new(reason.replace('\0', " ")).expect("null bytes removed").into_raw(); }
            ptr::null_mut()
        }
    }
}

/// # Safety
/// `generator` is live and no caller uses it after this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_world_generator_free(generator: *mut VtWorldGenerator) {
    if !generator.is_null() { drop(unsafe { Box::from_raw(generator) }); }
}

/// # Safety
/// `generator` is live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_world_generator_info(generator: *const VtWorldGenerator) -> VtWorldGeneratorInfo {
    unsafe { &*generator }.info
}

/// # Safety
/// `generator` stays live through the call and `out` is writable. The result is
/// owned until vt_generated_column_free, including an empty but completed column.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_world_generate_column(generator: *const VtWorldGenerator, x: i32, z: i32, out: *mut VtGeneratedColumn) -> bool {
    let generator = unsafe { &*generator };
    let half = generator.info.half_size / content::SECTION_BLOCKS as i32;
    if !(-half..half).contains(&x) || !(-half..half).contains(&z) { return false; }
    let column = Column::new(generator.plan.generate_chunk(x, z));
    unsafe { *out = VtGeneratedColumn { sections: column.raw.as_ptr(), section_count: column.raw.len(), owner: Box::into_raw(column) }; }
    true
}

/// # Safety
/// `column` came from a successful generation and is freed exactly once.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_generated_column_free(column: VtGeneratedColumn) {
    drop(unsafe { Box::from_raw(column.owner) });
}
