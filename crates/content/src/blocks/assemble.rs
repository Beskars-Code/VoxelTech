//! Turns block files into checked block types: resolves each model's base,
//! then builds one model per variant (the shared steps, then the variant's layer).

use std::collections::BTreeMap;

use super::glow::Glow;
use super::hardness::Hardness;
use super::block_file::{BlockFile, VariantFile, read_block_file};
use super::block_type::{BlockId, BlockType, Variant, VariantId};
use super::footprint::Footprint;
use super::surface::{SurfaceFile, SurfaceNames, SurfacePreset, Surfaces};
use crate::content_id::valid_id_part;
use crate::content_error::ContentError;
use crate::content_id::ContentId;
use crate::effects::Effect;
use crate::fluids::{Fluid, FluidState, read_fluid_file};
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

/// Assembles the block files and the world blocks of the fluid files (`fluid_files`), which share one set of IDs.
pub(crate) fn assemble(
    files: impl IntoIterator<Item = (String, String)>,
    fluid_files: impl IntoIterator<Item = (String, String)>,
    effects: &BTreeMap<ContentId, Effect>,
    presets: &BTreeMap<ContentId, SurfacePreset>,
) -> Result<BTreeMap<BlockId, BlockType>, ContentError> {
    let mut parsed: BTreeMap<BlockId, (String, BlockFile)> = BTreeMap::new();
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
    let mut blocks = BTreeMap::new();
    for (id, (label, file)) in &parsed {
        let block = build_block(id, file, fluids.get(id), &parsed, effects, presets).map_err(|message| ContentError::new(label, message))?;
        blocks.insert(id.clone(), block);
    }
    Ok(blocks)
}

fn build_block(
    id: &BlockId,
    file: &BlockFile,
    fluid: Option<&Fluid>,
    parsed: &BTreeMap<BlockId, (String, BlockFile)>,
    effects: &BTreeMap<ContentId, Effect>,
    presets: &BTreeMap<ContentId, SurfacePreset>,
) -> Result<BlockType, String> {
    check_name(&file.name)?;
    let footprint = check_footprint(file)?;
    let shared = shared_model(file, parsed, footprint, presets)?;
    let variants = match fluid {
        Some(_) => fluid_variants(id, file, &shared)?,
        None => build_variants(id, file, &shared)?,
    };
    let liquid = fluid.is_some();
    let (opaque, passable) = check_kind(file, liquid)?;
    check_connections(file, opaque, liquid)?;
    if opaque {
        variants.iter().try_for_each(check_full_cube)?;
    } else {
        check_solid_only(&variants)?;
    }
    let hardness = file.hardness.unwrap_or(Hardness::default_for(file.plant)).check()?;
    let blends_with = check_blends(id, &file.blends_with, parsed)?;
    if file.random_rotation && !opaque {
        return Err("only solid blocks set \"random_rotation\"".to_string());
    }
    // A fluid drawn as terrain faces (lava) glows like a solid block; the water material glows nowhere.
    let drawn_from_voxels = opaque || file.plant || fluid.is_some_and(|fluid| !fluid.see_through);
    let light = file.light.as_ref().map(|light| light.check(&shared.palette, drawn_from_voxels)).transpose()?;
    let effects = file.effects.check(effects, liquid)?;
    let placement = file.placement.as_ref().map(|placement| placement.check(file.plant, footprint)).transpose()?;
    check_rotation(file, opaque, liquid)?;
    let icon_animation = file.icon.as_ref().map(|icon| icon.check(light.as_ref())).transpose()?;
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
fn build_variants(id: &BlockId, file: &BlockFile, shared: &SharedModel) -> Result<Vec<Variant>, String> {
    if file.variants.is_empty() {
        return Ok(vec![build_variant(VariantId::whole_block(id), &file.name, shared, &VariantFile::default())?]);
    }
    let mut variants = Vec::new();
    for (key, variant) in &file.variants {
        variants.push(build_variant_file(id, key, variant, shared).map_err(|message| format!("variant '{key}': {message}"))?);
    }
    Ok(variants)
}

/// A fluid's variants, one per state a cell of it can be in, all with the block's model. The source is
/// the whole block (`voxeltech:water`), the others `level_1` to `level_7` and `falling`.
fn fluid_variants(id: &BlockId, file: &BlockFile, shared: &SharedModel) -> Result<Vec<Variant>, String> {
    let mut variants = Vec::new();
    for state in FluidState::all() {
        let variant_id = state.variant_key().map_or_else(|| VariantId::whole_block(id), |key| VariantId::of(id, &key));
        let mut variant = build_variant(variant_id, &file.name, shared, &VariantFile::default())?;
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

/// Details and glow stand on the faces of a full cube, so blocks that are not solid have neither.
fn check_solid_only(variants: &[Variant]) -> Result<(), String> {
    if variants.iter().any(|variant| variant.details.is_some()) {
        return Err("only solid blocks have 'details': they stand on the faces of a full cube".to_string());
    }
    if variants.iter().any(|variant| !variant.glow.is_empty()) {
        return Err("only solid blocks set 'glow'; a plant glows through its 'light'".to_string());
    }
    Ok(())
}

/// Every block named in `blends_with` exists and is not this block.
fn check_blends(id: &BlockId, blends_with: &[String], parsed: &BTreeMap<BlockId, (String, BlockFile)>) -> Result<Vec<BlockId>, String> {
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
    parsed: &BTreeMap<BlockId, (String, BlockFile)>,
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
    if let Some(wall) = file.placement.as_ref().and_then(|placement| placement.wall.as_ref()) {
        check_steps(&wall.steps, &shared.palette, BLOCK_SIZE).map_err(|message| format!("'placement.wall': {message}"))?;
        shared.wall_steps = Some(wall.steps.clone());
    }
    let details = file.details.as_ref().or_else(|| base_details(file, parsed));
    shared.details = details.map(|details| details.check(None, &shared.palette)).transpose()?;
    shared.glow = file.glow.as_ref().map(|glow| glow.check(&shared.palette)).transpose()?.unwrap_or_default();
    let surface = file.surface.as_ref().or_else(|| base_surface(file, parsed));
    let names = SurfaceNames { presets, palette: &shared.palette, details: shared.details.as_ref() };
    shared.surfaces = surface.map(|surface| surface.check(&Surfaces::default(), &names)).transpose()?.unwrap_or_default();
    Ok(shared)
}

/// The base block's details, which a block based on it takes when it has none of its own.
fn base_details<'a>(file: &BlockFile, parsed: &'a BTreeMap<BlockId, (String, BlockFile)>) -> Option<&'a DetailsFile> {
    let (_, base) = parsed.get(file.model.base.as_deref()?)?;
    base.details.as_ref()
}

/// The base block's surface, which a block based on it takes when it has none of its own (ores take stone's).
fn base_surface<'a>(file: &BlockFile, parsed: &'a BTreeMap<BlockId, (String, BlockFile)>) -> Option<&'a SurfaceFile> {
    let (_, base) = parsed.get(file.model.base.as_deref()?)?;
    base.surface.as_ref()
}

fn base_model<'a>(
    base: &str,
    parsed: &BTreeMap<BlockId, (String, BlockFile)>,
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

fn build_variant_file(block: &BlockId, key: &str, file: &VariantFile, shared: &SharedModel) -> Result<Variant, String> {
    if !valid_id_part(key) {
        return Err("variant names use only lowercase letters, digits and underscores".to_string());
    }
    check_name(&file.name)?;
    build_variant(VariantId::of(block, key), &file.name, shared, file)
}

/// A variant: the shared model with its layer on top (colors, steps, details, glow and surface).
fn build_variant(id: VariantId, name: &str, shared: &SharedModel, layer: &VariantFile) -> Result<Variant, String> {
    let steps = layer.steps.as_slice();
    let palette = shared.palette.with(&layer.colors)?;
    check_steps(steps, &palette, shared.size)?;
    let all_steps: Vec<Step> = shared.steps.iter().chain(steps).cloned().collect();
    if all_steps.is_empty() {
        return Err("the model needs at least one step".to_string());
    }
    let model = |size: Size, steps: Vec<Step>| ModelDefinition { size, palette: palette.clone(), steps, tiling: shared.tiling };
    let wall = shared.wall_steps.as_ref().map(|wall_steps| model(BLOCK_SIZE, wall_steps.iter().chain(steps).cloned().collect()));
    let details = match &layer.details {
        Some(own) => Some(own.check(shared.details.as_ref(), &palette)?),
        None => shared.details.clone(),
    };
    let mut glow = shared.glow.clone();
    if let Some(own) = &layer.glow {
        glow.extend(own.check(&palette)?);
    }
    let surfaces = match &layer.surface {
        Some(own) => own.check(&shared.surfaces, &SurfaceNames { presets: shared.presets, palette: &palette, details: details.as_ref() })?,
        None => shared.surfaces.clone(),
    };
    Ok(Variant { id, name: name.to_string(), model: model(shared.size, all_steps), wall, details, glow, surfaces, fluid: None })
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
