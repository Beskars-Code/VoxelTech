//! blocktool: checks definition files, renders PNG previews of block
//! models, creatures, effects, icons and features (trees, rocks, pools), and hashes the baked block atlases.
//! Run it from the repository root (see `docs/blocks.md` and `docs/entities.md`).

mod atlas_hashes;
mod detailed;
mod effect_preview;
mod feature_preview;
mod icon_sheet;
mod preview;

use std::path::{Path, PathBuf};
use std::process::ExitCode;

use content::{Content, Effect, EntityType, Feature, Icon, Look, Variant};

use picture::Figure;

const USAGE: &str = "usage:
  blocktool validate              check every definition file
  blocktool preview [ID...]       render PNG previews of blocks, variants, entities (in their
                                  starting look), wearables (worn on that look), effects
                                  (a strip of frames), icons (scaled up) and features (three
                                  samples on a plate of ground); all of them when no ID is given
  blocktool item-icons [ID...]    render item icons as a 1080p slot shows them (enlarged, on a dark
                                  slot and a light background) to item_icons.png, and the frames
                                  of animated ones; every item when no ID is given
  blocktool atlas-hashes          print a hash of each variant's baked face and details tiles:
                                  run it before and after changing a baker, then compare

options:
  --definitions <dir>   definitions folder (default: definitions)
  --out <dir>           preview folder (default: Saved/BlockPreviews)
  --compare <png>       item-icons: put an earlier item_icons.png on the left, into
                        icons_before_after.png";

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
    out_dir: PathBuf,
    compare: Option<PathBuf>,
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
            atlas_hashes::print_atlas_hashes(&content);
            Ok(())
        }
        Some(("preview", ids)) => preview(&content, ids, &options.out_dir),
        Some(("item-icons", ids)) => icon_sheet::write_icon_sheet(&content, ids, &options.out_dir, options.compare.as_deref()),
        _ => Err(USAGE.to_string()),
    }
}

fn print_counts(content: &Content) {
    println!(
        "OK: {} block types ({} variants), {} veins, {} features, {} landforms, {} biomes, {} precipitation kinds, {} weather types, {} weather effects, {} world types, {} entities, {} wearables, {} items, {} recipes, {} effects, {} icons",
        content.blocks().count(),
        content.variants().count(),
        content.veins().count(),
        content.features().count(),
        content.landforms().count(),
        content.biomes().count(),
        content.precipitations().count(),
        content.weather_types().count(),
        content.weather_effects().count(),
        content.world_types().count(),
        content.entities().count(),
        content.wearables().count(),
        content.items().count(),
        content.recipes().count(),
        content.effects().count(),
        content.icons().count()
    );
}

fn parse_options(args: Vec<String>) -> Result<Options, String> {
    let mut options =
        Options { definitions_dir: "definitions".into(), out_dir: "Saved/BlockPreviews".into(), compare: None, words: Vec::new() };
    let mut args = args.into_iter();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--definitions" => options.definitions_dir = args.next().ok_or(USAGE)?.into(),
            "--out" => options.out_dir = args.next().ok_or(USAGE)?.into(),
            "--compare" => options.compare = Some(args.next().ok_or(USAGE)?.into()),
            _ => options.words.push(arg),
        }
    }
    Ok(options)
}

/// One picture to render.
enum Subject<'a> {
    Block(&'a Variant),
    Effect(&'a Effect),
    Icon(&'a Icon),
    Feature(&'a Feature),
    Creature { name: String, entity: &'a EntityType, look: Look },
}

fn preview(content: &Content, ids: &[String], out_dir: &Path) -> Result<(), String> {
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
    std::fs::create_dir_all(out_dir).map_err(|err| format!("{}: {err}", out_dir.display()))?;
    for subject in subjects {
        let name = match &subject {
            Subject::Block(variant) => variant.id.to_string(),
            Subject::Effect(effect) => format!("effect_{}", effect.id),
            Subject::Icon(icon) => format!("icon_{}", icon.id),
            Subject::Feature(feature) => format!("feature_{}", feature.id),
            Subject::Creature { name, .. } => name.clone(),
        };
        let path = out_dir.join(format!("{}.png", name.replace([':', '/'], "_")));
        match &subject {
            Subject::Block(variant) => write_block_preview(variant, &path)?,
            Subject::Effect(effect) => effect_preview::write_effect_png(content, effect, &path)?,
            Subject::Icon(icon) => preview::write_icon_png(icon, &path)?,
            Subject::Feature(feature) => feature_preview::write_feature_png(content, feature.id.as_str(), &path)?,
            Subject::Creature { entity, look, .. } => preview::write_figure_png(&Figure::new(content, entity, look), &path)?,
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

/// A block's preview, with its raised details when it has any.
fn write_block_preview(variant: &Variant, path: &Path) -> Result<(), String> {
    let base = variant.model.bake();
    match variant.details.as_ref().map(|details| details.bake(&base)) {
        Some(details) => preview::write_detailed_block_png(&detailed::DetailedBlock { base: &base, details: &details }, path)?,
        None => preview::write_block_png(&base, path)?,
    }
    write_wall_preview(variant, path)
}

/// A block that hangs on walls also shows its wall model (hanging on a south wall, facing north) beside its preview.
fn write_wall_preview(variant: &Variant, path: &Path) -> Result<(), String> {
    let Some(wall) = &variant.wall else { return Ok(()) };
    let stem = path.file_stem().and_then(|stem| stem.to_str()).unwrap_or("block");
    let wall_path = path.with_file_name(format!("{stem}_wall.png"));
    preview::write_block_png(&wall.bake(), &wall_path)?;
    println!("{}", wall_path.display());
    Ok(())
}
