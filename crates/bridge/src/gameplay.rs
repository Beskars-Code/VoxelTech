//! Creatures, items and movement for the game, from the same definitions the
//! server uses: part meshes for whatever a creature wears, item names and
//! icons, and the movement step the server will also run.

use std::collections::BTreeMap;
use std::ffi::{c_char, c_void};
use std::ptr;

use content::{Content, EntityType, FULL_STACK, FluidState, Hardness, Look, Physics, Stacking, VOXELS_PER_SIDE, slot_limit};
use movement::{Blocks, Input, Motion};
use picture::{Figure, Voxels};

use crate::{VtDefinitionFile, VtMesh, VtPaletteEntry, VtText, borrowed, parse_files, slice, text, to_vt_mesh};

/// Straight at a creature's front (it faces +x): a player's head beside their chat lines.
const FRONT_VIEW: [f32; 3] = [-1.0, 0.0, 0.0];
/// How much the inventory's picture of the player looks down on them.
const PICTURE_PITCH: f32 = -0.25;

pub struct VtGameplay {
    pub(crate) content: Content,
    entities: Vec<String>,
    /// Every item ID, in ID order.
    items: Vec<String>,
    /// Indexed by palette number: whether the block stops movement.
    solid: Vec<bool>,
    /// Indexed by palette number: what aiming and breaking need to know.
    blocks: Vec<VtBlock>,
    /// Indexed by palette number: the variant's ID, empty for air and variants missing from the definitions.
    pub(crate) variants: Vec<String>,
}

/// What the game needs to aim at and break a block.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct VtBlock {
    /// Something you can aim at: not air, not a liquid.
    targetable: bool,
    /// Seconds to break by hand in survival; below 0 when it never breaks.
    hardness: f32,
    /// A fluid's still source, which an empty bucket takes up.
    fluid_source: bool,
}

/// # Safety
/// As for `vt_terrain_new`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_gameplay_new(
    files: *const VtDefinitionFile,
    file_count: usize,
    palette: *const VtPaletteEntry,
    palette_count: usize,
    error: *mut *mut c_char,
) -> *mut VtGameplay {
    let Some(content) = (unsafe { parse_files(files, file_count, error) }) else {
        return ptr::null_mut();
    };
    let palette = unsafe { slice(palette, palette_count) };
    let solid = solid_blocks(&content, palette);
    let blocks = palette_blocks(&content, palette);
    let variants = palette_variants(palette);
    let entities = content.entities().map(|entity| entity.id.to_string()).collect();
    let items = content.items().map(|item| item.id.clone()).collect();
    Box::into_raw(Box::new(VtGameplay { content, entities, items, solid, blocks, variants }))
}

/// Each palette number's variant ID; air stays empty.
fn palette_variants(palette: &[VtPaletteEntry]) -> Vec<String> {
    let mut variants = Vec::new();
    for entry in palette.iter().filter(|entry| entry.number != 0) {
        let number = usize::from(entry.number);
        if variants.len() <= number {
            variants.resize(number + 1, String::new());
        }
        variants[number] = unsafe { text(&entry.variant) };
    }
    variants
}

/// Air, passable blocks (liquids, most plants) and variants missing from the definitions do not stop movement.
fn solid_blocks(content: &Content, palette: &[VtPaletteEntry]) -> Vec<bool> {
    let passable_by_variant: BTreeMap<&str, bool> =
        content.blocks().flat_map(|block| block.variants.iter().map(|variant| (variant.id.as_str(), block.passable))).collect();
    let mut solid = Vec::new();
    for entry in palette {
        let number = usize::from(entry.number);
        if solid.len() <= number {
            solid.resize(number + 1, false);
        }
        let variant = unsafe { text(&entry.variant) };
        solid[number] = number != 0 && passable_by_variant.get(variant.as_str()) == Some(&false);
    }
    solid
}

/// Aiming and breaking facts for every palette number; air and removed variants stay default.
fn palette_blocks(content: &Content, palette: &[VtPaletteEntry]) -> Vec<VtBlock> {
    let mut blocks = Vec::new();
    for entry in palette {
        let number = usize::from(entry.number);
        if blocks.len() <= number {
            blocks.resize(number + 1, VtBlock::default());
        }
        let variant = unsafe { text(&entry.variant) };
        let Some((block, known)) = content.blocks().find_map(|block| Some((block, block.variants.iter().find(|known| known.id.as_str() == variant)?))) else {
            continue;
        };
        let hardness = match block.hardness {
            Hardness::Seconds(seconds) => seconds,
            Hardness::Unbreakable(_) => -1.0,
        };
        let fluid_source = known.fluid == Some(FluidState::Source);
        blocks[number] = VtBlock { targetable: number != 0 && !block.liquid(), hardness, fluid_source };
    }
    blocks
}

/// What aiming and breaking need to know about a palette number (all false and 0 for air).
///
/// # Safety
/// `gameplay` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_block(gameplay: *const VtGameplay, number: u16) -> VtBlock {
    unsafe { &*gameplay }.blocks.get(usize::from(number)).copied().unwrap_or_default()
}

/// How many item types there are: files in `definitions/items/` and every placeable block.
///
/// # Safety
/// `gameplay` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_item_count(gameplay: *const VtGameplay) -> u32 {
    unsafe { &*gameplay }.items.len() as u32
}

/// The ID of item N, in ID order. Lives as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live and `index` below the item count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_item_id(gameplay: *const VtGameplay, index: u32) -> VtText {
    let id = &unsafe { &*gameplay }.items[index as usize];
    VtText { data: id.as_ptr(), length: id.len() }
}

/// # Safety
/// `gameplay` must come from `vt_gameplay_new` and not be used afterwards.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_gameplay_free(gameplay: *mut VtGameplay) {
    if !gameplay.is_null() {
        drop(unsafe { Box::from_raw(gameplay) });
    }
}

pub(crate) fn entity(gameplay: &VtGameplay, index: u32) -> &EntityType {
    gameplay.content.entity(&gameplay.entities[index as usize]).expect("listed at creation")
}

/// The index of the creature players are.
///
/// # Safety
/// `gameplay` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_player_entity(gameplay: *const VtGameplay) -> u32 {
    let gameplay = unsafe { &*gameplay };
    let player = gameplay.content.player_entity().id.as_str();
    gameplay.entities.iter().position(|id| id == player).expect("the player is an entity") as u32
}

/// The entity number of a creature ID (`voxeltech:pig`), or -1 for an unknown one.
///
/// # Safety
/// `gameplay` must be live and `id` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_index(gameplay: *const VtGameplay, id: VtText) -> i32 {
    let gameplay = unsafe { &*gameplay };
    let id = unsafe { text(&id) };
    gameplay.entities.iter().position(|entity| *entity == id).map_or(-1, |index| index as i32)
}

#[repr(C)]
pub struct VtEntityInfo {
    width: f32,
    height: f32,
    eye_height: f32,
    part_count: u32,
    equipment_slot_count: u32,
    name: VtText,
}

/// # Safety
/// `gameplay` must be live and `entity` below the entity count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_info(gameplay: *const VtGameplay, entity_index: u32) -> VtEntityInfo {
    let entity = entity(unsafe { &*gameplay }, entity_index);
    VtEntityInfo {
        width: entity.body.width,
        height: entity.body.height,
        eye_height: entity.body.eye_height,
        part_count: entity.parts.len() as u32,
        equipment_slot_count: entity.equipment.slots.len() as u32,
        name: VtText { data: entity.name.as_ptr(), length: entity.name.len() },
    }
}

/// A value the server keeps for each creature of a type, such as health, shown as a bar.
#[repr(C)]
pub struct VtStat {
    id: VtText,
    name: VtText,
    max: f32,
    /// Its bar's color, sRGB.
    color: [u8; 3],
    /// The icon beside its bar.
    icon: VtText,
}

/// # Safety
/// `gameplay` must be live and `entity` below the entity count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_stat_count(gameplay: *const VtGameplay, entity_index: u32) -> u32 {
    entity(unsafe { &*gameplay }, entity_index).stats.len() as u32
}

/// Stat N of a creature, in file order. Its texts live as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live, `entity` below the entity count and `stat` below its stat count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_stat(gameplay: *const VtGameplay, entity_index: u32, stat: u32) -> VtStat {
    let stat = &entity(unsafe { &*gameplay }, entity_index).stats[stat as usize];
    VtStat {
        id: VtText { data: stat.id.as_ptr(), length: stat.id.len() },
        name: VtText { data: stat.name.as_ptr(), length: stat.name.len() },
        max: stat.max,
        color: stat.color,
        icon: VtText { data: stat.icon.as_str().as_ptr(), length: stat.icon.as_str().len() },
    }
}

/// One part of a creature's model; `vt_animator_step` says where it goes each frame.
#[repr(C)]
pub struct VtPart {
    name: VtText,
    /// The joint, in blocks from the point between the feet (x front, y up, z right).
    pivot: [f32; 3],
}

/// # Safety
/// `gameplay` must be live, `entity` and `part` in range. The name lives as long as `gameplay`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_part(gameplay: *const VtGameplay, entity_index: u32, part_index: u32) -> VtPart {
    let part = &entity(unsafe { &*gameplay }, entity_index).parts[part_index as usize];
    VtPart { name: VtText { data: part.name.as_ptr(), length: part.name.len() }, pivot: part.pivot.map(|voxels| voxels / VOXELS_PER_SIDE as f32) }
}

/// The name of an equipment slot, such as `shirt`. Slot N of the entity is
/// slot N of the server's equipment container.
///
/// # Safety
/// `gameplay` must be live, `entity` and `slot` in range. The name lives as long as `gameplay`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_equipment_slot(gameplay: *const VtGameplay, entity_index: u32, slot: u32) -> VtText {
    let name = &entity(unsafe { &*gameplay }, entity_index).equipment.slots[slot as usize];
    VtText { data: name.as_ptr(), length: name.len() }
}

/// Meshes every part of the creature in its default appearance, wearing the
/// given items. Items it cannot wear are skipped. Writes one mesh per part to
/// `out_meshes`, each relative to its part's joint; free each with `vt_mesh_free`.
///
/// # Safety
/// `gameplay` must be live, `worn_items` must hold `worn_count` texts and
/// `out_meshes` room for the entity's part count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_mesh(
    gameplay: *const VtGameplay,
    entity_index: u32,
    worn_items: *const VtText,
    worn_count: usize,
    seed: u32,
    out_meshes: *mut VtMesh,
) {
    let gameplay = unsafe { &*gameplay };
    let entity = entity(gameplay, entity_index);
    let look = unsafe { worn_look(gameplay, entity, slice(worn_items, worn_count)) };
    let side = VOXELS_PER_SIDE as f32;
    let painted = gameplay.content.paint_creature(entity, &look, Some(seed));
    for (index, (part, model)) in entity.parts.iter().zip(&painted.parts).enumerate() {
        let origin = [0, 1, 2].map(|axis| (part.at[axis] as f32 - part.pivot[axis]) / side);
        unsafe { *out_meshes.add(index) = to_vt_mesh(mesher::mesh_creature_part(model, origin, &painted.glow)) };
    }
}

/// Draws one part of the creature (such as the player's head, beside their chat
/// lines) seen from the front, in its default appearance wearing the given items,
/// into `out_rgba` (`size` by `size` RGBA8, rows top to bottom, transparent where
/// empty). Returns false when the creature has no part of that name.
///
/// # Safety
/// `gameplay` must be live, `entity` in range, `worn_items` must hold `worn_count`
/// texts and `out_rgba` hold `size * size * 4` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_part_icon(
    gameplay: *const VtGameplay,
    entity_index: u32,
    part: VtText,
    worn_items: *const VtText,
    worn_count: usize,
    size: u32,
    out_rgba: *mut u8,
) -> bool {
    let gameplay = unsafe { &*gameplay };
    let entity = entity(gameplay, entity_index);
    let part = unsafe { text(&part) };
    if !entity.parts.iter().any(|candidate| candidate.name == part) {
        return false;
    }
    let look = unsafe { worn_look(gameplay, entity, slice(worn_items, worn_count)) };
    let figure = Figure::with_parts(&gameplay.content, entity, &look, |candidate| candidate.name == part);
    // Seen from the front (a creature faces +x), its height and width fill the square.
    let [_, height, width] = figure.size().map(|side| side as f32);
    let image = picture::render(&figure, FRONT_VIEW, 0.5 * height.max(width), size as usize);
    unsafe { write_rgba(image, size, out_rgba) };
    true
}

/// Draws the whole creature wearing the given items, turned `yaw` degrees from
/// facing the viewer, seen a little from above: the player in the inventory.
/// Writes `size` by `size` RGBA8 to `out_rgba` (rows top to bottom, transparent where empty).
///
/// # Safety
/// `gameplay` must be live, `entity` in range, `worn_items` must hold `worn_count`
/// texts and `out_rgba` hold `size * size * 4` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_picture(
    gameplay: *const VtGameplay,
    entity_index: u32,
    worn_items: *const VtText,
    worn_count: usize,
    yaw: f32,
    size: u32,
    out_rgba: *mut u8,
) {
    let gameplay = unsafe { &*gameplay };
    let entity = entity(gameplay, entity_index);
    let look = unsafe { worn_look(gameplay, entity, slice(worn_items, worn_count)) };
    let figure = Figure::new(&gameplay.content, entity, &look);
    // Facing the viewer is looking along -x (a creature faces +x); turning swings that around the up axis.
    let (sin, cos) = yaw.to_radians().sin_cos();
    let direction = [-cos, PICTURE_PITCH, -sin];
    let [x, y, z] = figure.size().map(|side| side as f32);
    let image = picture::render(&figure, direction, 0.5 * y.max(x.hypot(z)) + 2.0, size as usize);
    unsafe { write_rgba(image, size, out_rgba) };
}

/// The creature's default appearance with the worn items it can wear put on.
///
/// # Safety
/// Each text in `worn_items` must point at live UTF-8 bytes of its length.
unsafe fn worn_look(gameplay: &VtGameplay, entity: &EntityType, worn_items: &[VtText]) -> Look {
    let mut look = entity.appearance.default.clone();
    for item in worn_items {
        let item = unsafe { text(item) };
        // A worn item's wearable, or a wearable itself (a creature's variant, such as voxeltech:cow_brown).
        let wearable = gameplay.content.worn_wearable(&item).or_else(|| gameplay.content.wearable(&item));
        if let Some(wearable) = wearable.filter(|wearable| wearable.entity == entity.id) {
            look.insert(wearable.slot.clone(), wearable.id.clone());
        }
    }
    if gameplay.content.check_look(entity, &look).is_err() {
        return entity.appearance.default.clone();
    }
    look
}

/// Copies a rendered image into RGBA8 texels, transparent where nothing was hit.
///
/// # Safety
/// `out_rgba` must hold `size * size * 4` bytes.
unsafe fn write_rgba(image: Vec<Option<[u8; 3]>>, size: u32, out_rgba: *mut u8) {
    let pixels = size as usize;
    let out = unsafe { std::slice::from_raw_parts_mut(out_rgba, pixels * pixels * 4) };
    for (texel, color) in out.as_chunks_mut::<4>().0.iter_mut().zip(image) {
        *texel = color.map_or([0; 4], |[r, g, b]| [r, g, b, 255]);
    }
}

#[repr(C)]
pub struct VtItem {
    name: VtText,
    /// How many fit in one slot of a player's containers (`vt_slot_limit` for any container).
    stack: u32,
    /// The creature and equipment slot it is worn in, or -1 for both when it is not worn.
    worn_entity: i32,
    worn_slot: i32,
    /// Whether it places a block.
    block: bool,
    /// The creature it spawns (a spawn egg), or -1.
    spawns: i32,
    /// Whether it holds a fluid it pours (a water bucket).
    pours_fluid: bool,
    /// Whether it is an empty container a fluid fills (a bucket).
    takes_fluid: bool,
    /// Whether it is a tool; the tool fields below are zero when it is not.
    tool: bool,
    /// The tool's kind (`pickaxe`), harvest level, speed against blocks of its kind, uses and damage per hit.
    tool_kind: VtText,
    tool_harvest: u32,
    tool_speed: f32,
    tool_durability: u32,
    tool_damage: f32,
    /// Seconds it burns as fuel; 0 when it does not burn.
    fuel: f32,
    /// How it stacks: `VT_STACK_SINGLE`, `VT_STACK_LIMITED` (up to `stack_limit`) or `VT_STACK_FULL`.
    stacking: u8,
    /// The most a slot holds for limited stacking, 1 for single, 0 for full (the container's full stack).
    stack_limit: u32,
}

/// How an item stacks, as `VtItem::stacking` passes it.
const STACK_SINGLE: u8 = 0;
const STACK_LIMITED: u8 = 1;
const STACK_FULL: u8 = 2;

/// Fills `out` and returns true for a known item ID.
///
/// # Safety
/// `gameplay` must be live and `out` writable. The name lives as long as `gameplay`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_item(gameplay: *const VtGameplay, id: VtText, out: *mut VtItem) -> bool {
    let gameplay = unsafe { &*gameplay };
    let id = unsafe { text(&id) };
    let Some(item) = gameplay.content.item(&id) else { return false };
    let (worn_entity, worn_slot) = worn_in(gameplay, &id).unwrap_or((-1, -1));
    let spawns = item.spawns.as_ref().and_then(|spawns| gameplay.entities.iter().position(|entity| entity == spawns.as_str())).map_or(-1, |index| index as i32);
    let name = VtText { data: item.name.as_ptr(), length: item.name.len() };
    let (pours_fluid, takes_fluid) = (item.fluid.is_some(), gameplay.content.holds_fluids(&id));
    let (stacking, stack_limit) = stacking_numbers(item.stacking);
    let tool = item.tool.as_ref();
    unsafe {
        *out = VtItem {
            name,
            stack: slot_limit(item.stacking, FULL_STACK),
            worn_entity,
            worn_slot,
            block: item.places.is_some(),
            spawns,
            pours_fluid,
            takes_fluid,
            tool: tool.is_some(),
            tool_kind: borrowed(tool.map_or("", |tool| tool.kind.as_str())),
            tool_harvest: tool.map_or(0, |tool| tool.harvest),
            tool_speed: tool.map_or(0.0, |tool| tool.speed),
            tool_durability: tool.map_or(0, |tool| tool.durability),
            tool_damage: tool.map_or(0.0, |tool| tool.damage),
            fuel: item.fuel.unwrap_or(0.0),
            stacking,
            stack_limit,
        }
    };
    true
}

/// The creature (its index) and equipment slot an item is worn in, `None` when it is not worn.
fn worn_in(gameplay: &VtGameplay, id: &str) -> Option<(i32, i32)> {
    let wearable = gameplay.content.worn_wearable(id)?;
    let entity = gameplay.entities.iter().position(|entity| entity == wearable.entity.as_str())?;
    let slots = &gameplay.content.entity(&gameplay.entities[entity])?.equipment.slots;
    Some((entity as i32, slots.iter().position(|slot| slot == &wearable.slot)? as i32))
}

/// How an item stacks, as `VtItem::stacking` and `stack_limit` pass it.
fn stacking_numbers(stacking: Stacking) -> (u8, u32) {
    match stacking {
        Stacking::Single => (STACK_SINGLE, 1),
        Stacking::Limited(most) => (STACK_LIMITED, most),
        Stacking::Full => (STACK_FULL, 0),
    }
}

/// How many of item `id` one slot holds in a container whose full stack is `full` (the server's
/// `container.stack_limit`): the shared rule the server checks with. 0 for an unknown item.
///
/// # Safety
/// `gameplay` must be live and `id` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_slot_limit(gameplay: *const VtGameplay, id: VtText, full: u32) -> u32 {
    let gameplay = unsafe { &*gameplay };
    gameplay.content.item(&unsafe { text(&id) }).map_or(0, |item| slot_limit(item.stacking, full))
}

/// How many frames item `id`'s icon loops through: 0 when it has nothing to draw, 1 when it
/// is still, `animated_frames` (the game's choice) when its block animates it (a torch's flame flickers).
///
/// # Safety
/// `gameplay` must be live and `id` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_item_icon_frames(gameplay: *const VtGameplay, id: VtText, animated_frames: u32) -> u32 {
    picture::item_icon_frames(&unsafe { &*gameplay }.content, &unsafe { text(&id) }, animated_frames)
}

/// Draws frame `frame` of `frames` of an item's icon into `out_rgba` (`size` by
/// `size` RGBA8, rows top to bottom, transparent around it). A worn item shows
/// its wearable on its own. Returns false when the item has nothing to draw yet.
///
/// # Safety
/// `gameplay` must be live and `out_rgba` hold `size * size * 4` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_item_icon(gameplay: *const VtGameplay, id: VtText, size: u32, frame: u32, frames: u32, out_rgba: *mut u8) -> bool {
    let content = &unsafe { &*gameplay }.content;
    let Some(icon) = picture::item_icon(content, &unsafe { text(&id) }, size as usize, frame, frames) else {
        return false;
    };
    let out = unsafe { std::slice::from_raw_parts_mut(out_rgba, icon.len() * 4) };
    out.copy_from_slice(icon.as_flattened());
    true
}

/// Where a creature is and how it moves, in blocks (x east, y up, z south).
#[repr(C)]
#[derive(Clone, Copy)]
pub struct VtMotion {
    position: [f64; 3],
    velocity: [f64; 3],
    on_ground: bool,
}

#[repr(C)]
pub struct VtMoveInput {
    /// Direction to move along x and z; longer than 1 counts as 1.
    direction: [f64; 2],
    jump: bool,
    /// Run at the creature's run speed instead of walking.
    sprint: bool,
    /// Fly instead of walk (only creatures with a fly speed); `rise` is 1 up, -1 down.
    fly: bool,
    rise: f64,
    /// Multiplies the speed along x and z (walking, running, flying); 1 is normal.
    speed: f64,
}

/// Returns the palette number of the block at a position, 0 for air.
pub type VtBlockAt = unsafe extern "C" fn(context: *mut c_void, x: i32, y: i32, z: i32) -> u16;

struct CallbackBlocks<'a> {
    solid: &'a [bool],
    block_at: VtBlockAt,
    context: *mut c_void,
}

impl Blocks for CallbackBlocks<'_> {
    fn is_solid(&self, [x, y, z]: [i32; 3]) -> bool {
        let number = unsafe { (self.block_at)(self.context, x, y, z) };
        self.solid.get(usize::from(number)).copied().unwrap_or(false)
    }
}

/// Moves a creature by one step (1/60 s) in a world of the given type.
/// Returns the motion unchanged when the world type is unknown.
///
/// # Safety
/// `gameplay` must be live, and `block_at` safe to call with `context` during this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_entity_step(
    gameplay: *const VtGameplay,
    entity_index: u32,
    world_type: VtText,
    motion: VtMotion,
    input: VtMoveInput,
    block_at: VtBlockAt,
    context: *mut c_void,
) -> VtMotion {
    let gameplay = unsafe { &*gameplay };
    let entity = entity(gameplay, entity_index);
    let Some(world) = gameplay.content.world_type(&unsafe { text(&world_type) }) else { return motion };
    let physics: Physics = world.physics;
    let blocks = CallbackBlocks { solid: &gameplay.solid, block_at, context };
    let state = Motion { position: motion.position, velocity: motion.velocity, on_ground: motion.on_ground };
    let input = Input { direction: input.direction, jump: input.jump, sprint: input.sprint, fly: input.fly, rise: input.rise, speed: input.speed };
    let next = movement::step(&entity.body, &entity.movement, &physics, state, input, &blocks);
    VtMotion { position: next.position, velocity: next.velocity, on_ground: next.on_ground }
}
