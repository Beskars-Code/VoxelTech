//! The C interface the Unreal game links (see `include/voxeltech_bridge.h`).
//! It wraps the content crate and the mesher, so the game bakes and meshes
//! blocks with exactly the code blocktool and the server use. A panic here
//! aborts the game instead of unwinding into C++.

mod animation;
mod effects;
mod gameplay;
mod generation;
mod horizon;
mod icons;
mod recipes;
mod route;
mod sky;
mod tags;
mod weather;
mod world;

use std::collections::{HashMap, HashSet};
use std::ffi::{CString, c_char};
use std::ptr;
use std::sync::Arc;

use content::{BlockType, Content, Facing};
use mesher::{DETAIL_TILE_TEXELS, MeshData, Mesher, PADDED_SIDE, RELIEF_VOXELS, TILE_TEXELS};

/// UTF-8 text that is not null-terminated.
#[repr(C)]
pub struct VtText {
    pub(crate) data: *const u8,
    pub(crate) length: usize,
}

#[repr(C)]
pub struct VtDefinitionFile {
    pub(crate) path: VtText,
    pub(crate) text: VtText,
}

#[repr(C)]
pub struct VtPaletteEntry {
    pub(crate) number: u16,
    pub(crate) variant: VtText,
}

/// A finished mesh. The arrays stay valid until `vt_mesh_free`.
#[repr(C)]
pub struct VtMesh {
    positions: *const f32,
    normals: *const f32,
    tangents: *const f32,
    bitangents: *const f32,
    uvs: *const f32,
    tiles: *const u32,
    colors: *const u8,
    neighbors: *const f32,
    vertex_count: usize,
    indices: *const u32,
    index_count: usize,
    owner: *mut MeshData,
}

pub struct VtTerrain {
    mesher: Arc<Mesher>,
    generation: generation::Source,
    home_world_type: String,
    /// Palette numbers of blocks that play ambient effects (a torch, leaves).
    ambient_effects: HashSet<u16>,
    /// Where the light of each block giving light shines from when it faces each way (`Facing::ALL` order), by
    /// palette number: a wall torch's at its flame's height.
    light_spots: HashMap<u16, [[f32; 3]; 6]>,
}

/// Where a block's light shines from in its model (blocks from its lowest corner): a little above its middle,
/// where a torch's flame is.
const LIGHT_POINT: [f32; 3] = [0.5, 0.6, 0.5];

/// Where a block's light shines from when it faces `facing`: moved with its shift (up to a tall torch's flame), but
/// on a wall only raised, kept in the middle of its cell, so a wall torch's light stays half a block from the wall
/// it hangs on instead of glaring on it.
fn light_spot(block: &BlockType, facing: Facing) -> [f32; 3] {
    let [x, rise, z] = block.shift(facing);
    let shift = if facing.is_side() { [0.0, rise, 0.0] } else { [x, rise, z] };
    facing.place(LIGHT_POINT, shift)
}

/// # Safety
/// The arrays must hold `file_count` and `palette_count` valid entries, and
/// `error` must point to writable storage for one pointer.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_new(
    files: *const VtDefinitionFile,
    file_count: usize,
    palette: *const VtPaletteEntry,
    palette_count: usize,
    error: *mut *mut c_char,
) -> *mut VtTerrain {
    let palette = unsafe { slice(palette, palette_count) };
    let Some(content) = (unsafe { parse_files(files, file_count, error) }) else { return ptr::null_mut() };
    match terrain(content, palette) {
        Ok(terrain) => Box::into_raw(Box::new(terrain)),
        Err(reason) => {
            let message = CString::new(reason.replace('\0', " ")).expect("no null bytes left");
            unsafe { *error = message.into_raw() };
            ptr::null_mut()
        }
    }
}

/// Parses the definition files, or writes the reason to `*error` (freed with
/// `vt_free_error`) and returns `None`.
///
/// # Safety
/// As for `vt_terrain_new`.
pub(crate) unsafe fn parse_files(files: *const VtDefinitionFile, file_count: usize, error: *mut *mut c_char) -> Option<Content> {
    let files = unsafe { slice(files, file_count) };
    let parsed = content::parse_content(files.iter().map(|file| unsafe { (text(&file.path), text(&file.text)) }));
    parsed
        .map_err(|err| {
            let message = CString::new(err.to_string().replace('\0', " ")).expect("no null bytes left");
            unsafe { *error = message.into_raw() };
        })
        .ok()
}

fn terrain(content: Content, palette: &[VtPaletteEntry]) -> Result<VtTerrain, String> {
    let entries: Vec<(u16, String)> = palette.iter().map(|entry| (entry.number, unsafe { text(&entry.variant) })).collect();
    let ambient_effects = entries
        .iter()
        .filter(|(_, variant)| content.block_of(variant).is_some_and(|block| !block.effects.ambient.is_empty()))
        .map(|&(number, _)| number)
        .collect();
    let light_spots = entries
        .iter()
        .filter_map(|(number, variant)| content.block_of(variant).filter(|block| block.light.is_some()).map(|block| (*number, block)))
        .map(|(number, block)| (number, Facing::ALL.map(|facing| light_spot(block, facing))))
        .collect();
    let mesher = Arc::new(Mesher::new(&content, entries.clone())?);
    let home_world_type = content.home_world_type().id.as_str().to_string();
    Ok(VtTerrain {
        mesher,
        generation: generation::Source::new(content, entries),
        home_world_type,
        ambient_effects,
        light_spots,
    })
}

/// # Safety
/// `terrain` must come from `vt_terrain_new` and not be used afterwards.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_free(terrain: *mut VtTerrain) {
    if !terrain.is_null() {
        drop(unsafe { Box::from_raw(terrain) });
    }
}

/// # Safety
/// `terrain` must be a live terrain. The text lives as long as the terrain.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_home_world_type(terrain: *const VtTerrain) -> VtText {
    let id = unsafe { &(*terrain).home_world_type };
    VtText { data: id.as_ptr(), length: id.len() }
}

/// A section's meshes: opaque blocks (with collision), see-through blocks
/// (leaves, cut out), opaque blocks that give light (with collision, casting no
/// shadows), the details volumes over faces of blocks with raised details (a
/// shell above the face, and skirts along its open edges), and liquid surfaces. Solid, cutout, lit and details vertices carry
/// their block's open sides in the color alpha (bit `i` for direction `i`),
/// which flush neighbors blend in the color red, and their tiles in `neighbors`.
#[repr(C)]
pub struct VtChunkMeshes {
    solid: VtMesh,
    cutout: VtMesh,
    lit: VtMesh,
    details: VtMesh,
    liquid: VtMesh,
}

/// Meshes one section. Safe to call from many threads at once on the same terrain.
///
/// # Safety
/// `terrain` must be live and `padded_blocks` must hold 17 * 17 * 17 numbers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_mesh(terrain: *const VtTerrain, padded_blocks: *const u16) -> VtChunkMeshes {
    let terrain = unsafe { &*terrain };
    let blocks = unsafe { slice(padded_blocks, PADDED_SIDE.pow(3)) };
    let meshes = terrain.mesher.mesh(blocks);
    VtChunkMeshes {
        solid: to_vt_mesh(meshes.solid),
        cutout: to_vt_mesh(meshes.cutout),
        lit: to_vt_mesh(meshes.lit),
        details: to_vt_mesh(meshes.details),
        liquid: to_vt_mesh(meshes.liquid),
    }
}

/// The voxel atlas: every block's 31 height slices of 32 by 32 RGBA8 texels.
#[repr(C)]
pub struct VtVoxelAtlas {
    slices_per_row: u32,
    width: u32,
    height: u32,
    /// Valid while the terrain lives.
    pixels: *const u8,
}

/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_voxel_atlas(terrain: *const VtTerrain) -> VtVoxelAtlas {
    let atlas = unsafe { (*terrain).mesher.voxel_atlas() };
    VtVoxelAtlas { slices_per_row: atlas.slices_per_row, width: atlas.width, height: atlas.height, pixels: atlas.pixels.as_ptr() }
}

/// Whether a palette number is a liquid, such as water.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_is_liquid(terrain: *const VtTerrain, number: u16) -> bool {
    unsafe { (*terrain).mesher.is_liquid(number) }
}

/// Whether a palette number is a see-through terrain block (leaves), drawn cut out: light from the sky passes it.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_is_see_through(terrain: *const VtTerrain, number: u16) -> bool {
    unsafe { (*terrain).mesher.is_see_through(number) }
}

/// A plant's voxel mesh (grass, flowers, a torch), centered on its block's bottom face,
/// in blocks; empty for any other block. A block with light marks its glowing voxels
/// with vertex alpha 255 (0 for the rest). Free it with `vt_mesh_free`.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_plant_mesh(terrain: *const VtTerrain, number: u16) -> VtMesh {
    to_vt_mesh(unsafe { (*terrain).mesher.plant_mesh(number) }.unwrap_or_default())
}

/// A plant's voxel mesh on a wall (a wall torch), placed like `vt_terrain_plant_mesh`
/// and drawn hanging on a south wall facing north; empty for blocks without one
/// (on a wall they show their own mesh turned). Free it with `vt_mesh_free`.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_wall_mesh(terrain: *const VtTerrain, number: u16) -> VtMesh {
    to_vt_mesh(unsafe { (*terrain).mesher.wall_mesh(number) }.unwrap_or_default())
}

/// Whether a ray from `origin` (blocks from the block's lowest corner: x,
/// height, z) along `direction` hits the block of palette number `number`
/// facing `facing` (`Facing::number`): anywhere in its cube for a full block,
/// only on one of its voxels for a plant (a torch's stick, not the air beside
/// it). A plant facing up is drawn turned `turns` quarter turns from north (a
/// meadow's random turn); one facing a side is turned to it.
///
/// # Safety
/// `terrain` must be live; `origin` and `direction` must hold 3 floats each.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_aim_hits(
    terrain: *const VtTerrain,
    number: u16,
    facing: u8,
    turns: u8,
    origin: *const f32,
    direction: *const f32,
) -> bool {
    let [origin, direction] = [origin, direction].map(|vector| unsafe { *vector.cast::<[f32; 3]>() });
    let facing = Facing::from_number(facing).unwrap_or(Facing::Up);
    unsafe { (*terrain).mesher.aim_hits(number, facing, turns, origin, direction) }
}

/// A box in a block: its lowest and highest corners, in blocks from the block's lowest corner (x, height, z).
#[repr(C)]
pub struct VtBox {
    low: [f32; 3],
    high: [f32; 3],
}

/// The box around what can be aimed at in a block (as `vt_terrain_aim_hits`
/// takes it): the whole cube for a full block, the box its voxels fill for a plant.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_aim_box(terrain: *const VtTerrain, number: u16, facing: u8, turns: u8) -> VtBox {
    let facing = Facing::from_number(facing).unwrap_or(Facing::Up);
    let (low, high) = unsafe { (*terrain).mesher.aim_box(number, facing, turns) };
    VtBox { low, high }
}

/// Where part `part` of a block of this palette number facing `facing` is from its first part, in blocks (x east,
/// y up, z south), into `out_offset`. False, leaving it alone, for a part the block does not have (and for air).
///
/// # Safety
/// `terrain` must be live and `out_offset` must point to 3 writable values.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_part_offset(terrain: *const VtTerrain, number: u16, facing: u8, part: u16, out_offset: *mut i32) -> bool {
    let facing = Facing::from_number(facing).unwrap_or(Facing::Up);
    let Some(offset) = unsafe { &*terrain }.mesher.part_offset(number, facing, part) else { return false };
    let out = unsafe { std::slice::from_raw_parts_mut(out_offset, 3) };
    for (slot, cells) in out.iter_mut().zip(offset) {
        *slot = cells as i32;
    }
    true
}

/// How many cells a block of this palette number takes: 1 for most blocks (and air), 2 for a tall torch.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_parts(terrain: *const VtTerrain, number: u16) -> u16 {
    unsafe { &*terrain }.mesher.parts(number)
}

/// Whether blocks of this palette number play ambient effects (a torch's
/// flame, leaves falling), so the game finds where they stand.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_has_ambient_effects(terrain: *const VtTerrain, number: u16) -> bool {
    unsafe { &*terrain }.ambient_effects.contains(&number)
}

/// The light a block gives off: its level (how many blocks it reaches, 0 for
/// none), its color, how much it flickers (0 steady to 1), and where it shines
/// from when the block faces each way (`Facing::ALL` order; blocks from its
/// lowest corner: x, height, z), a wall torch's at its tip.
#[repr(C)]
pub struct VtLight {
    level: u8,
    color: [u8; 3],
    flicker: f32,
    spots: [[f32; 3]; 6],
}

/// The light a palette number gives off, such as a torch's; level 0 for none.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_light(terrain: *const VtTerrain, number: u16) -> VtLight {
    let terrain = unsafe { &*terrain };
    let spots = terrain.light_spots.get(&number).copied().unwrap_or_default();
    terrain.mesher.light(number).map_or(VtLight { level: 0, color: [0; 3], flicker: 0.0, spots }, |light| VtLight {
        level: light.level,
        color: light.color,
        flicker: light.flicker,
        spots,
    })
}

/// The average color seen looking down on a block (sRGB), which maps draw it in;
/// `found` is false for air.
#[repr(C)]
pub struct VtTopColor {
    found: bool,
    color: [u8; 3],
}

/// The top color of a palette number.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_top_color(terrain: *const VtTerrain, number: u16) -> VtTopColor {
    let color = unsafe { (*terrain).mesher.top_color(number) };
    VtTopColor { found: color.is_some(), color: color.unwrap_or([0; 3]) }
}

pub(crate) fn to_vt_mesh(mesh: MeshData) -> VtMesh {
    let mesh = Box::new(mesh);
    VtMesh {
        positions: mesh.positions.as_ptr().cast(),
        normals: mesh.normals.as_ptr().cast(),
        tangents: mesh.tangents.as_ptr().cast(),
        bitangents: mesh.bitangents.as_ptr().cast(),
        uvs: mesh.uvs.as_ptr().cast(),
        tiles: mesh.tiles.as_ptr(),
        colors: mesh.colors.as_ptr().cast(),
        neighbors: mesh.neighbors.as_ptr().cast(),
        vertex_count: mesh.positions.len(),
        indices: mesh.indices.as_ptr(),
        index_count: mesh.indices.len(),
        owner: Box::into_raw(mesh),
    }
}

/// How the tile atlas is laid out, for the terrain material.
#[repr(C)]
pub struct VtAtlas {
    tiles_per_row: u32,
    tile_rows: u32,
    tile_texels: u32,
    mip_count: u32,
    /// How deep the darkest height is, as a share of a block's side.
    relief_depth: f32,
}

/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_atlas(terrain: *const VtTerrain) -> VtAtlas {
    let atlas = unsafe { (*terrain).mesher.atlas() };
    VtAtlas {
        tiles_per_row: atlas.tiles_per_row,
        tile_rows: atlas.tile_rows,
        tile_texels: TILE_TEXELS as u32,
        mip_count: atlas.mips.len() as u32,
        relief_depth: RELIEF_VOXELS as f32 / content::VOXELS_PER_SIDE as f32,
    }
}

/// RGBA8 pixels of one atlas mip level. Mip 0 is `tiles_per_row * tile_texels`
/// wide and `tile_rows * tile_texels` tall; each level halves both.
///
/// # Safety
/// `terrain` must be live and `level` below the mip count. The pixels live as long as the terrain.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_atlas_mip(terrain: *const VtTerrain, level: u32) -> *const u8 {
    unsafe { (*terrain).mesher.atlas().mips[level as usize].as_ptr() }
}

/// How the details atlas is laid out: one tile per face of each block with
/// details, holding the face's whole details pattern, with no mips.
///
/// # Safety
/// `terrain` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_details_atlas(terrain: *const VtTerrain) -> VtAtlas {
    let atlas = unsafe { (*terrain).mesher.details_atlas() };
    VtAtlas {
        tiles_per_row: atlas.tiles_per_row,
        tile_rows: atlas.tile_rows,
        tile_texels: DETAIL_TILE_TEXELS as u32,
        mip_count: 1,
        relief_depth: 0.0,
    }
}

/// RGBA8 pixels of the details atlas: each face's raised details pattern,
/// color in RGB and, in alpha, height * 28 (0 to 8 voxels, 0 for none) plus
/// how brightly the color glows (0 to 27).
///
/// # Safety
/// `terrain` must be live. The pixels live as long as the terrain.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_details_atlas_pixels(terrain: *const VtTerrain) -> *const u8 {
    unsafe { (*terrain).mesher.details_atlas().pixels.as_ptr() }
}

/// RGBA8 pixels of one mip level of the surface atlas, laid out like the tile
/// atlas (`vt_terrain_atlas_mip`): how each texel's voxel takes light, its
/// roughness, specular, metallic and facets (0 to 255).
///
/// # Safety
/// `terrain` must be live and `level` below the mip count. The pixels live as long as the terrain.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_surface_atlas_mip(terrain: *const VtTerrain, level: u32) -> *const u8 {
    unsafe { (*terrain).mesher.atlas().surfaces[level as usize].as_ptr() }
}

/// RGBA8 pixels laid out like the details atlas: how each detail takes light,
/// its roughness, specular, metallic and facets (0 to 255; all 0 where there
/// is no detail).
///
/// # Safety
/// `terrain` must be live. The pixels live as long as the terrain.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_terrain_details_surface_pixels(terrain: *const VtTerrain) -> *const u8 {
    unsafe { (*terrain).mesher.details_atlas().surfaces.as_ptr() }
}

/// # Safety
/// `mesh` must come from `vt_terrain_mesh` and be freed only once.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_mesh_free(mesh: VtMesh) {
    if !mesh.owner.is_null() {
        drop(unsafe { Box::from_raw(mesh.owner) });
    }
}

/// # Safety
/// `error` must come from `vt_terrain_new`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_free_error(error: *mut c_char) {
    if !error.is_null() {
        drop(unsafe { CString::from_raw(error) });
    }
}

pub(crate) unsafe fn slice<'a, T>(data: *const T, count: usize) -> &'a [T] {
    if count == 0 { &[] } else { unsafe { std::slice::from_raw_parts(data, count) } }
}

pub(crate) unsafe fn text(text: &VtText) -> String {
    String::from_utf8_lossy(unsafe { slice(text.data, text.length) }).into_owned()
}

/// A text the game reads in place: it must live as long as the game uses it (content's texts live as long as the gameplay).
pub(crate) fn borrowed(text: &str) -> VtText {
    VtText { data: text.as_ptr(), length: text.len() }
}
