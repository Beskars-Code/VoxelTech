//! blocktool: checks definition files, renders PNG previews of block
//! models, creatures, effects, icons and features (trees, rocks, pools), plays
//! creature animations as looping PNGs, and hashes the baked block atlases.
//! Run it from the repository root (see `docs/blocks.md` and `docs/entities.md`).

mod atlas_hashes;
mod light_blocks;

mod previews;

use std::path::{Path, PathBuf};
use std::process::ExitCode;

use content::{Content, Effect, EntityType, Feature, Icon, Look, TagKind, Variant};

use picture::Figure;

const USAGE: &str = "usage:
  blocktool validate              check every definition file
  blocktool preview [ID...]       render PNG previews of blocks, variants, entities (in their
                                  starting look), wearables (worn on that look), effects
                                  (a strip of frames), icons (scaled up) and features (three
                                  samples on a plate of ground); all of them when no ID is given
  blocktool animate [ENTITY...]   play each creature's animation in clips (idle, walk, start_stop,
                                  jump, run_jump, look, swing, fly), each saved as a looping
                                  animated PNG, animate_<entity>_<clip>.png; every creature
                                  when no ID is given
  blocktool item-icons [ID...]    render item icons as a 1080p slot shows them (enlarged, on a dark
                                  slot and a light background) to item_icons.png, and the frames
                                  of animated ones; every item when no ID is given
  blocktool atlas-hashes          print a hash of each variant's baked face and details tiles:
                                  run it before and after changing a baker, then compare
  blocktool light-blocks          print how each variant takes part in the voxel lighting (the
                                  bridge's table): kind, filter, emitted light, whether it stops
                                  the sky's column, and how many of its 512 shape cells are set

options:
  --definitions <dir>   definitions folder (default: definitions)
  --out <dir>           exact output folder (default: Saved/Previews by kind)
  --compare <png>       item-icons: put an earlier item_icons.png on the left, into
                        icons_before_after.png
  --before <dir>        animate: play the same clips from this older copy of the
                        definitions on the left";

fn main() -> ExitCode {
    match run(std::env::args().skip(1).collect()) {
        Ok(()) => ExitCode::SUCCESS,
        Err(message) => {
            eprintln!("{message}");
            ExitCode::FAILURE
        }
    }
}

struct Options {
    definitions_dir: PathBuf,
    out_dir: Option<PathBuf>,
    compare: Option<PathBuf>,
    before: Option<PathBuf>,
    words: Vec<String>,
}

fn run(args: Vec<String>) -> Result<(), String> {
    let options = parse_options(args)?;
    let content = content::load_content(&options.definitions_dir).map_err(|err| err.to_string())?;
    match options.words.split_first().map(|(command, rest)| (command.as_str(), rest)) {
        Some(("validate", [])) => {
            print_counts(&content);
            Ok(())
        }
        Some(("atlas-hashes", [])) => {
            atlas_hashes::print_atlas_hashes(&content)
        }
        Some(("light-blocks", [])) => light_blocks::print_light_blocks(&content),
        Some(("preview", ids)) => preview(&content, ids, options.out_dir.as_deref()),
        Some(("item-icons", ids)) => previews::icon_sheet::write_icon_sheet(&content, ids, options.out_dir.as_deref().unwrap_or(Path::new("Saved/Previews/ItemIcons")), options.compare.as_deref()),
        Some(("animate", ids)) => animate(&content, ids, options.before.as_deref(), options.out_dir.as_deref()),
        _ => Err(USAGE.to_string()),
    }
}

fn print_counts(content: &Content) {
    println!(
        "OK: {} block types ({} variants), {} fluids, {} fluid reactions, {} surface presets, {} veins, {} features, {} landforms, {} biomes, {} precipitation kinds, {} weather types, {} weather effects, {} world types, {} animations, {} entities, {} wearables, {} items, {} item tags, {} block tags, {} recipes, {} machine recipes, {} materials, {} forms, {} machines, {} effects, {} icons",
        content.blocks().count(),
        content.variants().count(),
        content.fluids().count(),
        content.fluid_reactions().count(),
        content.surface_presets().count(),
        content.veins().count(),
        content.features().count(),
        content.landforms().count(),
        content.biomes().count(),
        content.precipitations().count(),
        content.weather_types().count(),
        content.weather_effects().count(),
        content.world_types().count(),
        content.animation_count(),
        content.entities().count(),
        content.wearables().count(),
        content.items().count(),
        content.tags().all(TagKind::Item).count(),
        content.tags().all(TagKind::Block).count(),
        content.recipes().count(),
        content.machine_recipes().count(),
        content.materials().count(),
        content.forms().count(),
        content.machines().count(),
        content.effects().count(),
        content.icons().count()
    );
}

fn parse_options(args: Vec<String>) -> Result<Options, String> {
    let mut options =
        Options { definitions_dir: "definitions".into(), out_dir: None, compare: None, before: None, words: Vec::new() };
    let mut args = args.into_iter();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--definitions" => options.definitions_dir = args.next().ok_or(USAGE)?.into(),
            "--out" => options.out_dir = Some(args.next().ok_or(USAGE)?.into()),
            "--compare" => options.compare = Some(args.next().ok_or(USAGE)?.into()),
            "--before" => options.before = Some(args.next().ok_or(USAGE)?.into()),
            _ => options.words.push(arg),
        }
    }
    Ok(options)
}

/// Every clip of each creature named (all of them when none is), optionally beside an older version.
fn animate(content: &Content, ids: &[String], before: Option<&Path>, out_dir: Option<&Path>) -> Result<(), String> {
    let before = before.map(|dir| content::load_content(dir).map_err(|err| format!("--before: {err}"))).transpose()?;
    let entities: Vec<&EntityType> = if ids.is_empty() {
        content.entities().collect()
    } else {
        ids.iter().map(|id| content.entity(id).ok_or_else(|| format!("no creature '{id}'"))).collect::<Result<_, _>>()?
    };
    for entity in entities {
        let directory = out_dir.map(Path::to_path_buf).unwrap_or_else(|| Path::new("Saved/Previews/Animations").join(entity.id.as_str().replace([':', '/'], "_")));
        std::fs::create_dir_all(&directory).map_err(|err| format!("{}: {err}", directory.display()))?;
        previews::animate::write_clips(content, entity, before.as_ref(), &directory)?;
    }
    Ok(())
}

/// One picture to render.
enum Subject<'a> {
    Block(&'a Variant),
    Effect(&'a Effect),
    Icon(&'a Icon),
    Feature(&'a Feature),
    Creature { name: String, entity: &'a EntityType, look: Look },
}

fn preview(content: &Content, ids: &[String], out_dir: Option<&Path>) -> Result<(), String> {
    let subjects: Vec<Subject> = if ids.is_empty() {
        let blocks = content.variants().map(Subject::Block);
        let creatures = content.entities().map(|entity| Subject::Creature { name: entity.id.to_string(), entity, look: content.starting_look(entity) });
        let icons = content.icons().map(Subject::Icon);
        let features = content.features().map(Subject::Feature);
        blocks.chain(creatures).chain(content.effects().map(Subject::Effect)).chain(icons).chain(features).collect()
    } else {
        let mut chosen = Vec::new();
        for id in ids {
            chosen.extend(find_subjects(content, id)?);
        }
        chosen
    };
    for subject in subjects {
        let (name, kind) = match &subject {
            Subject::Block(variant) => (variant.id.to_string(), "Blocks"),
            Subject::Effect(effect) => (format!("effect_{}", effect.id), "Effects"),
            Subject::Icon(icon) => (format!("icon_{}", icon.id), "Icons"),
            Subject::Feature(feature) => (format!("feature_{}", feature.id), "Features"),
            Subject::Creature { name, .. } => (name.clone(), "Creatures"),
        };
        let directory = out_dir.map(Path::to_path_buf).unwrap_or_else(|| Path::new("Saved/Previews").join(kind));
        std::fs::create_dir_all(&directory).map_err(|err| format!("{}: {err}", directory.display()))?;
        let path = directory.join(format!("{}.png", name.replace([':', '/'], "_")));
        match &subject {
            Subject::Block(variant) => write_block_preview(variant, &path)?,
            Subject::Effect(effect) => previews::effect_preview::write_effect_png(content, effect, &path)?,
            Subject::Icon(icon) => previews::write_icon_png(icon, &path)?,
            Subject::Feature(feature) => previews::feature_preview::write_feature_png(content, feature.id.as_str(), &path)?,
            Subject::Creature { entity, look, .. } => write_creature_preview(content, entity, look, &path)?,
        }
        println!("{}", path.display());
    }
    Ok(())
}

/// A block ID gives all its variants and a variant ID that one. An entity
/// shows how it starts, and a wearable shows that look wearing it.
fn find_subjects<'a>(content: &'a Content, id: &str) -> Result<Vec<Subject<'a>>, String> {
    if let Some(block) = content.block(id) {
        return Ok(block.variants.iter().map(Subject::Block).collect());
    }
    let single = content
        .variant(id)
        .map(Subject::Block)
        .or_else(|| content.effect(id).map(Subject::Effect))
        .or_else(|| content.icon(id).map(Subject::Icon))
        .or_else(|| content.feature(id).map(Subject::Feature));
    if let Some(subject) = single {
        return Ok(vec![subject]);
    }
    if let Some(entity) = content.entity(id) {
        return Ok(vec![Subject::Creature { name: id.to_string(), entity, look: content.starting_look(entity) }]);
    }
    if let Some(wearable) = content.wearable(id).or_else(|| content.worn_wearable(id)) {
        let entity = content.entity(wearable.entity.as_str()).expect("checked at load");
        let mut look = content.starting_look(entity);
        look.insert(wearable.slot.clone(), wearable.id.clone());
        content.check_look(entity, &look)?;
        return Ok(vec![Subject::Creature { name: id.to_string(), entity, look }]);
    }
    let known: Vec<&str> = content
        .variants()
        .map(|variant| variant.id.as_str())
        .chain(content.entities().map(|entity| entity.id.as_str()))
        .chain(content.wearables().map(|wearable| wearable.id.as_str()))
        .chain(content.effects().map(|effect| effect.id.as_str()))
        .chain(content.icons().map(|icon| icon.id.as_str()))
        .chain(content.features().map(|feature| feature.id.as_str()))
        .collect();
    Err(format!("no block, variant, entity, wearable, effect, icon or feature '{id}', known: {}", known.join(", ")))
}

/// A creature's preview and, when its look's colors vary from one creature to the next, a row of them (`_colors.png`).
fn write_creature_preview(content: &Content, entity: &EntityType, look: &Look, path: &Path) -> Result<(), String> {
    previews::write_figure_png(&Figure::new(content, entity, look), path)?;
    if !content.look_varies(entity, look) {
        return Ok(());
    }
    let stem = path.file_stem().and_then(|stem| stem.to_str()).unwrap_or("creature");
    let colors_path = path.with_file_name(format!("{stem}_colors.png"));
    previews::write_numbered_figures_png(content, entity, look, &colors_path)?;
    println!("{}", colors_path.display());
    Ok(())
}

/// A block's preview, with its raised details when it has any.
fn write_block_preview(variant: &Variant, path: &Path) -> Result<(), String> {
    let base = variant.model.bake();
    match variant.details.as_ref().map(|details| details.bake(&base)) {
        Some(details) => previews::write_detailed_block_png(&previews::DetailedBlock { base: &base, details: &details }, path)?,
        None => previews::write_block_png(&base, path)?,
    }
    write_wall_preview(variant, path)
}

/// A block that hangs on walls also shows its wall model (hanging on a south wall, facing north) beside its preview.
fn write_wall_preview(variant: &Variant, path: &Path) -> Result<(), String> {
    let Some(wall) = &variant.wall else { return Ok(()) };
    let stem = path.file_stem().and_then(|stem| stem.to_str()).unwrap_or("block");
    let wall_path = path.with_file_name(format!("{stem}_wall.png"));
    previews::write_block_png(&wall.bake(), &wall_path)?;
    println!("{}", wall_path.display());
    Ok(())
}
