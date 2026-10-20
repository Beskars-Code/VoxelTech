//! Visual effects for the game (`crates/effects`): which blocks play which
//! effects, the meshes of the shapes particles take, and each frame's particles
//! written straight into the floats the game uploads to its particle texture,
//! grouped by shape (one batch each).

use std::collections::HashMap;
use std::ffi::{c_char, c_void};
use std::ptr;
use std::sync::Arc;

use content::{Content, Facing, Rgb, Trigger, VOXELS_PER_SIDE};
use effects::{EffectRef, Effects, Frame, ParticleView, Pose, Source};

use crate::{VtDefinitionFile, VtMesh, VtPaletteEntry, VtText, parse_files, slice, text, to_vt_mesh};

/// Floats per particle: three RGBA texels (see `vt_effects_step`).
const FLOATS_PER_PARTICLE: usize = 12;
const CENTIMETERS_PER_BLOCK: f64 = 100.0;

/// What a palette entry plays.
struct BlockEffects {
    variant: String,
    ambient: Vec<EffectRef>,
    contact: Option<EffectRef>,
    waterfall: Vec<EffectRef>,
    triggered: HashMap<Trigger, EffectRef>,
    /// How far its effects move when it faces each way (`Facing::ALL` order), in blocks before turning.
    shifts: [[f32; 3]; 6],
}

pub struct VtEffects {
    content: Content,
    effects: Effects,
    blocks: HashMap<u16, BlockEffects>,
    /// Each block's voxel colors, worked out the first time an effect needs them.
    colors: HashMap<u16, Arc<[Rgb]>>,
}

/// A block near which ambient effects may play: its lowest corner (blocks, y up),
/// its palette number, whether the block below it is air (0 or 1), and the way
/// it faces (`Facing::number`).
#[repr(C)]
pub struct VtEffectSpot {
    x: i32,
    y: i32,
    z: i32,
    number: u16,
    air_below: u8,
    facing: u8,
    height: f32,
    waterfall: u8,
    influence: f32,
}

/// This frame: the camera (blocks: x, height, z), the wind at it (blocks per
/// second along x and z), the seconds since the last frame, and the point
/// (blocks) particle positions are written relative to.
#[repr(C)]
pub struct VtEffectsFrame {
    camera: [f64; 3],
    wind: [f32; 2],
    seconds: f32,
    origin: [f64; 3],
}

/// The height (blocks) of the top of the ground below a point (blocks: x, height, z).
pub type VtFloorBelow = unsafe extern "C" fn(context: *mut c_void, x: f64, y: f64, z: f64) -> f64;

/// # Safety
/// As for `vt_terrain_new`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_new(
    files: *const VtDefinitionFile,
    file_count: usize,
    palette: *const VtPaletteEntry,
    palette_count: usize,
    seed: u64,
    error: *mut *mut c_char,
) -> *mut VtEffects {
    let Some(content) = (unsafe { parse_files(files, file_count, error) }) else { return ptr::null_mut() };
    let effects = Effects::new(&content, seed);
    let palette = unsafe { slice(palette, palette_count) };
    let blocks = palette
        .iter()
        .filter_map(|entry| {
            let variant = unsafe { text(&entry.variant) };
            block_effects(&content, &effects, variant).map(|block| (entry.number, block))
        })
        .collect();
    Box::into_raw(Box::new(VtEffects { content, effects, blocks, colors: HashMap::new() }))
}

fn block_effects(content: &Content, effects: &Effects, variant: String) -> Option<BlockEffects> {
    let block = content.block_of(&variant)?;
    let find = |id: &content::ContentId| effects.effect(id.as_str());
    let ambient = block.effects.ambient.iter().filter_map(find).collect();
    let triggered = block.effects.triggered.iter().filter_map(|(&trigger, id)| find(id).map(|effect| (trigger, effect))).collect();
    let shifts = Facing::ALL.map(|facing| block.shift(facing));
    let interactions = block.fluid.as_ref().map(|fluid| &fluid.interactions);
    let contact = interactions.and_then(|profile| profile.contact.as_ref()).and_then(find);
    let waterfall = interactions.and_then(|profile| profile.waterfall.as_ref()).and_then(find).into_iter().collect();
    Some(BlockEffects { variant, ambient, contact, waterfall, triggered, shifts })
}

/// # Safety
/// `effects` must come from `vt_effects_new` and not be used afterwards.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_free(effects: *mut VtEffects) {
    if !effects.is_null() {
        drop(unsafe { Box::from_raw(effects) });
    }
}

/// Replaces the ambient effects of a chunk column with those of its blocks in `spots`.
///
/// # Safety
/// `effects` must be live and `spots` must hold `count` entries.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_set_column(effects: *mut VtEffects, chunk_x: i32, chunk_z: i32, spots: *const VtEffectSpot, count: usize) {
    let effects = unsafe { &mut *effects };
    let mut sources = Vec::new();
    for spot in unsafe { slice(spots, count) } {
        let Some(block) = effects.blocks.get(&spot.number) else { continue };
        let facing = Facing::from_number(spot.facing).unwrap_or(Facing::Up);
        let mut shift = block.shifts[usize::from(facing.number())];
        shift[1] += spot.height;
        let pose = Pose { facing, shift };
        let ambient = if spot.waterfall != 0 { block.waterfall.clone() } else { block.ambient.clone() };
        let source = Source { block: [spot.x, spot.y, spot.z], pose, colors: effects.colors_of(spot.number), air_below: spot.air_below != 0, influence: spot.influence };
        sources.extend(ambient.into_iter().map(|effect| (effect, source.clone())));
    }
    effects.effects.set_column([chunk_x, chunk_z], &sources);
}

/// Plays the effect the block of palette number `number` at `x, y, z` (its
/// lowest corner, blocks) plays once at `trigger` (its place in `Trigger::ALL`:
/// 0 when it breaks), if it has one.
///
/// # Safety
/// `effects` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_trigger(effects: *mut VtEffects, trigger: u8, x: i32, y: i32, z: i32, number: u16) {
    let effects = unsafe { &mut *effects };
    let Some(trigger) = Trigger::ALL.get(usize::from(trigger)) else { return };
    let Some(&effect) = effects.blocks.get(&number).and_then(|block| block.triggered.get(trigger)) else { return };
    let colors = effects.colors_of(number);
    effects.effects.play(effect, [x, y, z].map(f64::from), &colors);
}

/// Plays the bursts of the effect with ID `id` once in the block whose lowest
/// corner is `x, y, z` (blocks), with the colors of the block of palette number
/// `number` (0 for none). False when there is no such effect, or it only plays on and on.
///
/// # Safety
/// `effects` must be live and `id` valid text.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_play(effects: *mut VtEffects, id: VtText, x: f64, y: f64, z: f64, number: u16) -> bool {
    let effects = unsafe { &mut *effects };
    let Some(effect) = effects.effects.effect(&unsafe { text(&id) }) else { return false };
    let colors = effects.colors_of(number);
    effects.effects.play(effect, [x, y, z], &colors)
}

/// Plays the fluid's contact effect centered on its actual surface (blocks, y up).
/// # Safety
/// `effects` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_fluid_contact(effects: *mut VtEffects, number: u16, x: f64, y: f64, z: f64, influence: f32) -> bool {
    let effects = unsafe { &mut *effects };
    let Some(effect) = effects.blocks.get(&number).and_then(|block| block.contact) else { return false };
    let colors = effects.colors_of(number);
    let center = 15.0 / VOXELS_PER_SIDE as f64;
    effects.effects.play_with_influence(effect, [x - center, y, z - center], &colors, influence)
}

/// How many shapes particles take.
///
/// # Safety
/// `effects` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_shape_count(effects: *const VtEffects) -> usize {
    unsafe { &*effects }.effects.shapes().len()
}

/// One shape's mesh, centered on its middle, in blocks at its voxels' own
/// size (a block's voxel); each vertex has its voxel's color. Free it with `vt_mesh_free`.
///
/// # Safety
/// `effects` must be live and `shape` below `vt_effects_shape_count`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_shape_mesh(effects: *const VtEffects, shape: usize) -> VtMesh {
    let model = &unsafe { &*effects }.effects.shapes()[shape].model;
    let origin = model.size().map(|side| -(side as f32) / 2.0 / VOXELS_PER_SIDE as f32);
    to_vt_mesh(mesher::mesh_part(model, origin))
}

/// Whether a shape's particles are see-through (smoke), so the game draws them blended rather than solid.
///
/// # Safety
/// `effects` must be live and `shape` below `vt_effects_shape_count`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_shape_see_through(effects: *const VtEffects, shape: usize) -> bool {
    unsafe { &*effects }.effects.shapes()[shape].see_through
}

/// Moves the particles a frame on and writes them into `texels`, grouped by
/// shape: shape `s` fills particles `s * per_shape` onward (at most `per_shape`),
/// and `counts[s]` gets how many it wrote. Each particle is 12 floats (three
/// RGBA texels) in Unreal's axes and centimeters: position relative to
/// `frame.origin` and how big its shape's voxels are (in block voxels); sRGB
/// tint (0 to 1) and opacity; the rotation quaternion's x, y and z (w is the
/// positive rest) and glow.
///
/// # Safety
/// `effects` and `frame` must be live, `floor` callable with `context`,
/// `counts` must hold `vt_effects_shape_count` numbers and `texels` that many
/// times `per_shape * 12` floats.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_effects_step(
    effects: *mut VtEffects,
    frame: *const VtEffectsFrame,
    floor: VtFloorBelow,
    context: *mut c_void,
    texels: *mut f32,
    per_shape: usize,
    counts: *mut u32,
) {
    let (effects, frame) = unsafe { (&mut *effects, &*frame) };
    let step = Frame { camera: frame.camera, wind: frame.wind, seconds: frame.seconds };
    effects.effects.step(&step, |[x, y, z]| unsafe { floor(context, x, y, z) });
    let shapes = effects.effects.shapes().len();
    let counts = unsafe { std::slice::from_raw_parts_mut(counts, shapes) };
    let out = unsafe { std::slice::from_raw_parts_mut(texels, shapes * per_shape * FLOATS_PER_PARTICLE) };
    let particles = out.as_chunks_mut::<FLOATS_PER_PARTICLE>().0;
    counts.fill(0);
    for particle in effects.effects.views() {
        let written = counts[particle.shape] as usize;
        if written < per_shape {
            particles[particle.shape * per_shape + written] = particle_texels(&particle, frame.origin);
            counts[particle.shape] += 1;
        }
    }
}

impl VtEffects {
    fn colors_of(&mut self, number: u16) -> Arc<[Rgb]> {
        let Some(block) = self.blocks.get(&number) else { return Arc::from([]) };
        let content = &self.content;
        self.colors
            .entry(number)
            .or_insert_with(|| {
                content.variant(&block.variant).map_or_else(|| Arc::from([]), |variant| effects::block_colors(&variant.model.bake()).into())
            })
            .clone()
    }
}

/// One particle's three texels. Unreal's x, y and z are the game's x, z and
/// height; swapping two axes mirrors space, so the turn goes the other way.
fn particle_texels(particle: &ParticleView, origin: [f64; 3]) -> [f32; FLOATS_PER_PARTICLE] {
    let at = |axis: usize| ((particle.center[axis] - origin[axis]) * CENTIMETERS_PER_BLOCK) as f32;
    let [x, y, z, w] = particle.rotation;
    let sign = if w < 0.0 { -1.0 } else { 1.0 };
    let color = particle.color.map(|channel| f32::from(channel) / 255.0);
    [
        at(0),
        at(2),
        at(1),
        particle.scale,
        color[0],
        color[1],
        color[2],
        particle.opacity,
        -x * sign,
        -z * sign,
        -y * sign,
        particle.glow,
    ]
}
