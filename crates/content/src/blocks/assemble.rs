//! Turns block files into checked block types: resolves each model's base,
//! then builds one model per variant (the shared steps, then the variant's layer).

use std::collections::BTreeMap;

use super::effects::BlockEffects;
use super::glow::Glow;
use super::hardness::Hardness;
use super::block_file::{BlockFile, VariantFile, read_block_file};
use super::block_type::{BlockId, BlockType, Variant, VariantId};
use super::footprint::Footprint;
use super::icon::IconAnimation;
use super::light::BlockLight;
use super::placement::Placement;
use super::surface::{SurfaceFile, SurfaceNames, SurfacePreset, Surfaces};
use super::uses::Uses;
use crate::content_id::valid_id_part;
use crate::content_error::ContentError;
use crate::content_id::ContentId;
use crate::effects::Effect;
use crate::fluids::{Fluid, FluidState, read_fluid_file};
use crate::harvest::{Harvest, ItemDrop};
use crate::model::{BLOCK_SIZE, DetailsDefinition, DetailsFile, ModelDefinition, Palette, Size, Step};

/// Colors and steps every variant of a block starts from.
struct SharedModel<'a> {
    palette: Palette,
    steps: Vec<Step>,
    /// Plants keep their own shapes; every other block tiles into its neighbors.
    tiling: bool,
    /// The size of its model in voxels: one block, or every cell a bigger block takes.
    size: Size,
    /// The steps of its model on a wall, when it has one: run instead of `steps`.
    wall_steps: Option<Vec<Step>>,
    /// The block's details (its own, else its base's), under each variant's own.
    details: Option<DetailsDefinition>,
    /// The block's glowing colors, besides each variant's own.
    glow: Vec<Glow>,
    /// The block's surface (its own, else its base's), under each variant's own.
    surfaces: Surfaces,
    /// The surface presets surfaces may name.
    presets: &'a BTreeMap<ContentId, SurfacePreset>,
}

/// A variant another file adds to a block (a material's ore to `voxeltech:ore`), as if the block file listed it.
pub(crate) struct AddedVariant {
    /// The file adding it, for errors.
    pub label: String,
    pub block: String,
    pub key: String,
    pub layer: VariantFile,
    /// The harvest level it needs with its block's `harvest.tool`, when it sets one.
    pub harvest_level: Option<u32>,
}

/// Block files by block ID, each with the file it came from.
type ParsedFiles = BTreeMap<BlockId, (String, BlockFile)>;

/// Assembles the block files, with the variants other files add, and the world blocks of the fluid files
/// (`fluid_files`), which share one set of IDs.
pub(crate) fn assemble(
    files: impl IntoIterator<Item = (String, String)>,
    fluid_files: impl IntoIterator<Item = (String, String)>,
    added: Vec<AddedVariant>,
    effects: &BTreeMap<ContentId, Effect>,
    presets: &BTreeMap<ContentId, SurfacePreset>,
) -> Result<BTreeMap<BlockId, BlockType>, ContentError> {
    let (mut parsed, fluids) = read_files(files, fluid_files, effects)?;
    for variant in added {
        add_variant(&mut parsed, variant)?;
    }
    let mut blocks = BTreeMap::new();
    for (id, (label, file)) in &parsed {
        let block = build_block(id, file, fluids.get(id), &parsed, effects, presets).map_err(|message| ContentError::new(label, message))?;
        blocks.insert(id.clone(), block);
    }
    Ok(blocks)
}

/// Reads the block files and the fluid files' world blocks, and each fluid's flow, refusing a block ID used twice.
fn read_files(
    files: impl IntoIterator<Item = (String, String)>,
    fluid_files: impl IntoIterator<Item = (String, String)>,
    effects: &BTreeMap<ContentId, Effect>,
) -> Result<(ParsedFiles, BTreeMap<BlockId, Fluid>), ContentError> {
    let mut parsed: ParsedFiles = BTreeMap::new();
    let mut fluids: BTreeMap<BlockId, Fluid> = BTreeMap::new();
    let blocks = files.into_iter().map(|(label, text)| (read_block_file(&text).map(|file| (file, None)), label));
    let fluid_blocks = fluid_files.into_iter().map(|(label, text)| (read_fluid_file(&text, effects).map(|(file, fluid)| (file, Some(fluid))), label));
    for (read, label) in blocks.chain(fluid_blocks) {
        let (file, fluid) = read.map_err(|message| ContentError::new(&label, message))?;
        let id = BlockId::parse(&file.id).map_err(|message| ContentError::new(&label, message))?;
        if let Some((first, _)) = parsed.get(&id) {
            return Err(ContentError::new(&label, format!("block ID '{id}' is already used by {first}")));
        }
        fluids.extend(fluid.map(|fluid| (id.clone(), fluid)));
        parsed.insert(id, (label, file));
    }
    Ok((parsed, fluids))
}

/// Puts an added variant in its block's file, refusing a block that does not exist or already has that variant.
fn add_variant(parsed: &mut ParsedFiles, added: AddedVariant) -> Result<(), ContentError> {
    let AddedVariant { label, block, key, mut layer, harvest_level } = added;
    let missing = || ContentError::new(&label, format!("there is no block '{block}' to add variant '{key}' to"));
    let (block_label, file) = parsed.get_mut(block.as_str()).ok_or_else(missing)?;
    if file.variants.contains_key(&key) {
        return Err(ContentError::new(&label, format!("variant '{block}/{key}' is already listed in {block_label}")));
    }
    if let Some(level) = harvest_level {
        let no_tool = || ContentError::new(&label, format!("'{block}' has no 'harvest.tool' for the harvest level of '{key}'"));
        let tool = file.harvest.as_ref().map(|harvest| harvest.tool.clone()).ok_or_else(no_tool)?;
        layer.harvest = Some(Harvest { tool, level });
    }
    file.variants.insert(key, layer);
    Ok(())
}

fn build_block(
    id: &BlockId,
    file: &BlockFile,
    fluid: Option<&Fluid>,
    parsed: &ParsedFiles,
    effects: &BTreeMap<ContentId, Effect>,
    presets: &BTreeMap<ContentId, SurfacePreset>,
) -> Result<BlockType, String> {
    let footprint = check_footprint(file)?;
    let shared = shared_model(file, parsed, footprint, presets)?;
    let (variants, opaque, passable) = shaped_variants(id, file, fluid.is_some(), &shared)?;
    let (light, effects, icon_animation) = check_presentation(file, &shared, opaque, fluid, effects)?;
    let (hardness, blends_with, placement) = check_behavior(id, file, parsed, footprint)?;
    Ok(BlockType {
        id: id.clone(),
        name: file.name.clone(),
        opaque,
        connects: file.connects,
        fluid: fluid.cloned(),
        plant: file.plant,
        passable,
        footprint,
        hardness,
        blends_with,
        random_rotation: file.random_rotation,
        rotation: file.rotation,
        light,
        effects,
        placement,
        icon_animation,
        variants,
    })
}

/// The block's variants, and whether it is opaque and passable, with what its kind allows checked.
fn shaped_variants(id: &BlockId, file: &BlockFile, liquid: bool, shared: &SharedModel) -> Result<(Vec<Variant>, bool, bool), String> {
    let (opaque, passable) = check_kind(file, liquid)?;
    check_connections(file, opaque, liquid)?;
    check_rotation(file, opaque, liquid)?;
    let variants = variants_of(id, file, liquid, shared)?;
    check_variant_shapes(file, &variants, opaque)?;
    Ok((variants, opaque, passable))
}

/// Every variant of the block, a fluid's (`liquid`) one per state, with the block's uses under each variant's own.
fn variants_of(id: &BlockId, file: &BlockFile, liquid: bool, shared: &SharedModel) -> Result<Vec<Variant>, String> {
    let uses = Uses::read(&file.harvest, &file.drops, file.fuel, &file.opens)?;
    if liquid { fluid_variants(id, file, shared, &uses) } else { build_variants(id, file, shared, &uses) }
}

/// A solid block's variants fill their whole cube; other blocks have nothing that stands on a cube's faces.
fn check_variant_shapes(file: &BlockFile, variants: &[Variant], opaque: bool) -> Result<(), String> {
    if opaque { variants.iter().try_for_each(check_full_cube) } else { check_solid_only(file, variants) }
}

/// Its light, the effects it plays and how its icon moves.
fn check_presentation(
    file: &BlockFile,
    shared: &SharedModel,
    opaque: bool,
    fluid: Option<&Fluid>,
    effects: &BTreeMap<ContentId, Effect>,
) -> Result<(Option<BlockLight>, BlockEffects, Option<IconAnimation>), String> {
    // A fluid drawn as terrain faces (lava) glows like a solid block; the water material glows nowhere.
    let drawn_from_voxels = opaque || file.plant || fluid.is_some_and(|fluid| !fluid.see_through);
    let light = file.light.as_ref().map(|light| light.check(&shared.palette, drawn_from_voxels)).transpose()?;
    let effects = file.effects.check(effects, fluid.is_some())?;
    let icon_animation = file.icon.as_ref().map(|icon| icon.check(light.as_ref())).transpose()?;
    Ok((light, effects, icon_animation))
}

/// Its name, how long it takes to break, the blocks it blends with and where it may be placed.
fn check_behavior(id: &BlockId, file: &BlockFile, parsed: &ParsedFiles, footprint: Footprint) -> Result<(Hardness, Vec<BlockId>, Option<Placement>), String> {
    check_name(&file.name)?;
    let hardness = file.hardness.unwrap_or(Hardness::default_for(file.plant)).check()?;
    let blends_with = check_blends(id, &file.blends_with, parsed)?;
    let placement = file.placement.as_ref().map(|placement| placement.check(file.plant, footprint)).transpose()?;
    Ok((hardness, blends_with, placement))
}

fn check_connections(file: &BlockFile, opaque: bool, liquid: bool) -> Result<(), String> {
    if !file.connects {
        return Ok(());
    }
    if opaque || file.plant || liquid {
        return Err("'connects' is for see-through terrain blocks, not solid blocks, plants or fluids".to_string());
    }
    Ok(())
}

fn check_rotation(file: &BlockFile, opaque: bool, liquid: bool) -> Result<(), String> {
    if file.rotation == super::rotation::BlockRotation::Fixed {
        return Ok(());
    }
    if !opaque || liquid || file.placement.is_some() {
        return Err("'rotation' is for solid full blocks without hanging placement rules".to_string());
    }
    if file.random_rotation {
        return Err("'rotation' and 'random_rotation' cannot be combined".to_string());
    }
    Ok(())
}

/// The block's variants: the whole block when the file lists none.
fn build_variants(id: &BlockId, file: &BlockFile, shared: &SharedModel, uses: &Uses) -> Result<Vec<Variant>, String> {
    if file.variants.is_empty() {
        return Ok(vec![build_variant(VariantId::whole_block(id), &file.name, shared, &VariantFile::default(), uses)?]);
    }
    let mut variants = Vec::new();
    for (key, variant) in &file.variants {
        variants.push(build_variant_file(id, key, variant, shared, uses).map_err(|message| format!("variant '{key}': {message}"))?);
    }
    Ok(variants)
}

/// A fluid's variants, one per state a cell of it can be in, all with the block's model. The source is
/// the whole block (`voxeltech:water`), the others `level_1` to `level_7` and `falling`.
fn fluid_variants(id: &BlockId, file: &BlockFile, shared: &SharedModel, uses: &Uses) -> Result<Vec<Variant>, String> {
    let mut variants = Vec::new();
    for state in FluidState::all() {
        let variant_id = state.variant_key().map_or_else(|| VariantId::whole_block(id), |key| VariantId::of(id, &key));
        let mut variant = build_variant(variant_id, &file.name, shared, &VariantFile::default(), uses)?;
        variant.fluid = Some(state);
        variants.push(variant);
    }
    Ok(variants)
}

/// The cells it takes. Only plants take more than one for now: they are drawn as their own model, while
/// other blocks are drawn as the faces of one cube. A model on a wall is one block big.
fn check_footprint(file: &BlockFile) -> Result<Footprint, String> {
    let Some(size) = file.size else { return Ok(Footprint::SINGLE) };
    let footprint = Footprint::check(size)?;
    if !footprint.is_single() && !file.plant {
        return Err("only plants take more than one cell ('size'): other blocks are drawn as the faces of one cube".to_string());
    }
    if !footprint.is_single() && file.placement.as_ref().is_some_and(|placement| placement.wall.is_some()) {
        return Err("a block taking more than one cell ('size') has no 'placement.wall' model yet".to_string());
    }
    Ok(footprint)
}

/// A solid block fills its whole cube, so it always touches its neighbors: dents
/// and bumps belong in `details`, drawn on top.
fn check_full_cube(variant: &Variant) -> Result<(), String> {
    let model = variant.model.bake();
    let side = BLOCK_SIZE[0];
    let outer = |coordinate: usize| coordinate == 0 || coordinate == side - 1;
    for z in 0..side {
        for y in 0..side {
            for x in (0..side).filter(|&x| outer(x) || outer(y) || outer(z)) {
                if model.color_at(x, y, z).is_none() {
                    return Err(format!(
                        "'{}' leaves voxel ({x}, {y}, {z}) on its surface empty: a solid block fills its whole cube, \
                         so put bumps and dents in 'details' instead (no 'relief')",
                        variant.id
                    ));
                }
            }
        }
    }
    Ok(())
}

/// Details, glow and a random rotation of the faces stand on a full cube's faces, so blocks that are not solid have none.
fn check_solid_only(file: &BlockFile, variants: &[Variant]) -> Result<(), String> {
    if variants.iter().any(|variant| variant.details.is_some()) {
        return Err("only solid blocks have 'details': they stand on the faces of a full cube".to_string());
    }
    if variants.iter().any(|variant| !variant.glow.is_empty()) {
        return Err("only solid blocks set 'glow'; a plant glows through its 'light'".to_string());
    }
    if file.random_rotation {
        return Err("only solid blocks set \"random_rotation\"".to_string());
    }
    Ok(())
}

/// Every block named in `blends_with` exists and is not this block.
fn check_blends(id: &BlockId, blends_with: &[String], parsed: &ParsedFiles) -> Result<Vec<BlockId>, String> {
    let mut blocks = Vec::new();
    for other in blends_with {
        let other_id = BlockId::parse(other).map_err(|message| format!("'blends_with': {message}"))?;
        if &other_id == id || !parsed.contains_key(&other_id) {
            return Err(format!("'blends_with': '{other}' is not another block"));
        }
        blocks.push(other_id);
    }
    Ok(blocks)
}

/// Whether the block hides what is behind it and whether creatures move through it,
/// from its kind: a plain block, a fluid (`liquid`, never opaque) or a plant.
fn check_kind(file: &BlockFile, liquid: bool) -> Result<(bool, bool), String> {
    if file.passable.is_some() && !file.plant {
        return Err("only plants set \"passable\"; fluids always are, other blocks never".to_string());
    }
    // A plant is drawn as its own model, so it never hides the faces behind it.
    let opaque = file.opaque && !file.plant;
    Ok((opaque, liquid || (file.plant && file.passable.unwrap_or(true))))
}

fn shared_model<'a>(
    file: &BlockFile,
    parsed: &ParsedFiles,
    footprint: Footprint,
    presets: &'a BTreeMap<ContentId, SurfacePreset>,
) -> Result<SharedModel<'a>, String> {
    let mut shared = shared_steps(file, parsed, footprint, presets)?;
    let details = file.details.as_ref().or_else(|| base_details(file, parsed));
    shared.details = details.map(|details| details.check(None, &shared.palette)).transpose()?;
    shared.glow = file.glow.as_ref().map(|glow| glow.check(&shared.palette)).transpose()?.unwrap_or_default();
    let surface = file.surface.as_ref().or_else(|| base_surface(file, parsed));
    let names = SurfaceNames { presets, palette: &shared.palette, details: shared.details.as_ref() };
    shared.surfaces = surface.map(|surface| surface.check(&Surfaces::default(), &names)).transpose()?.unwrap_or_default();
    Ok(shared)
}

/// The base's colors and steps (none without a base), then the block's own, and its steps on a wall.
fn shared_steps<'a>(
    file: &BlockFile,
    parsed: &ParsedFiles,
    footprint: Footprint,
    presets: &'a BTreeMap<ContentId, SurfacePreset>,
) -> Result<SharedModel<'a>, String> {
    let mut shared = match &file.model.base {
        Some(base) => base_model(base, parsed, presets)?,
        None => SharedModel {
            palette: Palette::empty(),
            steps: Vec::new(),
            tiling: true,
            size: BLOCK_SIZE,
            wall_steps: None,
            details: None,
            glow: Vec::new(),
            surfaces: Surfaces::default(),
            presets,
        },
    };
    shared.tiling = !file.plant;
    shared.size = footprint.voxels();
    shared.palette = shared.palette.with(&file.model.colors)?;
    check_steps(&file.model.steps, &shared.palette, shared.size)?;
    shared.steps.extend(file.model.steps.iter().cloned());
    shared.wall_steps = wall_steps(file, &shared.palette)?;
    Ok(shared)
}

/// The steps of its model on a wall, when it has one.
fn wall_steps(file: &BlockFile, palette: &Palette) -> Result<Option<Vec<Step>>, String> {
    let Some(wall) = file.placement.as_ref().and_then(|placement| placement.wall.as_ref()) else { return Ok(None) };
    check_steps(&wall.steps, palette, BLOCK_SIZE).map_err(|message| format!("'placement.wall': {message}"))?;
    Ok(Some(wall.steps.clone()))
}

/// The base block's details, which a block based on it takes when it has none of its own.
fn base_details<'a>(file: &BlockFile, parsed: &'a ParsedFiles) -> Option<&'a DetailsFile> {
    let (_, base) = parsed.get(file.model.base.as_deref()?)?;
    base.details.as_ref()
}

/// The base block's surface, which a block based on it takes when it has none of its own (ores take stone's).
fn base_surface<'a>(file: &BlockFile, parsed: &'a ParsedFiles) -> Option<&'a SurfaceFile> {
    let (_, base) = parsed.get(file.model.base.as_deref()?)?;
    base.surface.as_ref()
}

fn base_model<'a>(
    base: &str,
    parsed: &ParsedFiles,
    presets: &'a BTreeMap<ContentId, SurfacePreset>,
) -> Result<SharedModel<'a>, String> {
    let (_, base_file) = parsed.get(base).ok_or_else(|| format!("'model.base': there is no block '{base}'"))?;
    if base_file.model.base.is_some() || !base_file.variants.is_empty() {
        return Err(format!("'model.base': '{base}' must be a block with no base and no variants"));
    }
    let palette = Palette::empty().with(&base_file.model.colors)?;
    let steps = base_file.model.steps.clone();
    Ok(SharedModel { palette, steps, tiling: true, size: BLOCK_SIZE, wall_steps: None, details: None, glow: Vec::new(), surfaces: Surfaces::default(), presets })
}

fn build_variant_file(block: &BlockId, key: &str, file: &VariantFile, shared: &SharedModel, uses: &Uses) -> Result<Variant, String> {
    if !valid_id_part(key) {
        return Err("variant names use only lowercase letters, digits and underscores".to_string());
    }
    check_name(&file.name)?;
    build_variant(VariantId::of(block, key), &file.name, shared, file, uses)
}

/// A variant: the shared model with its layer on top (colors, steps, details, glow and surface), and its uses over
/// its block's (`block_uses`).
fn build_variant(id: VariantId, name: &str, shared: &SharedModel, layer: &VariantFile, block_uses: &Uses) -> Result<Variant, String> {
    let palette = shared.palette.with(&layer.colors)?;
    let (model, wall) = variant_models(shared, layer, &palette)?;
    let (details, glow) = variant_details_and_glow(shared, layer, &palette)?;
    let surfaces = variant_surfaces(shared, layer, &palette, details.as_ref())?;
    let uses = Uses::read(&layer.harvest, &layer.drops, layer.fuel, &layer.opens)?.over(block_uses);
    let drops = uses.drops.unwrap_or_else(|| vec![ItemDrop { item: id.as_str().to_string(), count: [1, 1], chance: 1.0 }]);
    Ok(Variant { id, name: name.to_string(), model, wall, details, glow, surfaces, fluid: None, harvest: uses.harvest, drops, fuel: uses.fuel, opens: uses.opens })
}

/// Its model (the shared steps, then its own), and its model on a wall when the block has one.
fn variant_models(shared: &SharedModel, layer: &VariantFile, palette: &Palette) -> Result<(ModelDefinition, Option<ModelDefinition>), String> {
    let steps = layer.steps.as_slice();
    check_steps(steps, palette, shared.size)?;
    let all_steps: Vec<Step> = shared.steps.iter().chain(steps).cloned().collect();
    if all_steps.is_empty() {
        return Err("the model needs at least one step".to_string());
    }
    let model = |size: Size, steps: Vec<Step>| ModelDefinition { size, palette: palette.clone(), steps, tiling: shared.tiling };
    let wall = shared.wall_steps.as_ref().map(|wall_steps| model(BLOCK_SIZE, wall_steps.iter().chain(steps).cloned().collect()));
    Ok((model(shared.size, all_steps), wall))
}

/// Its details (its own on the block's, else the block's) and glowing colors (the block's, then its own).
fn variant_details_and_glow(shared: &SharedModel, layer: &VariantFile, palette: &Palette) -> Result<(Option<DetailsDefinition>, Vec<Glow>), String> {
    let details = match &layer.details {
        Some(own) => Some(own.check(shared.details.as_ref(), palette)?),
        None => shared.details.clone(),
    };
    let mut glow = shared.glow.clone();
    if let Some(own) = &layer.glow {
        glow.extend(own.check(palette)?);
    }
    Ok((details, glow))
}

/// How its voxels take light: its own surface on the block's, else the block's.
fn variant_surfaces(shared: &SharedModel, layer: &VariantFile, palette: &Palette, details: Option<&DetailsDefinition>) -> Result<Surfaces, String> {
    match &layer.surface {
        Some(own) => own.check(&shared.surfaces, &SurfaceNames { presets: shared.presets, palette, details }),
        None => Ok(shared.surfaces.clone()),
    }
}

fn check_steps(steps: &[Step], palette: &Palette, size: Size) -> Result<(), String> {
    for (index, step) in steps.iter().enumerate() {
        step.check(palette, size).map_err(|message| format!("step {} ({}): {message}", index + 1, step.kind()))?;
    }
    Ok(())
}

fn check_name(name: &str) -> Result<(), String> {
    if name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    Ok(())
}
