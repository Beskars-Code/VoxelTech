//! blocktool: checks definition files and renders PNG previews of block
//! models, creatures, effects and icons. Run it from the repository root (see `docs/blocks.md`
//! and `docs/entities.md`).

mod detailed;
mod effect_preview;
mod preview;

use std::path::{Path, PathBuf};
use std::process::ExitCode;

use content::{Content, Effect, EntityType, Icon, Look, Variant};

use picture::Figure;

const USAGE: &str = "usage:
  blocktool validate              check every definition file
  blocktool preview [ID...]       render PNG previews of blocks, variants, entities (in their
                                  starting look), wearables (worn on that look), effects
                                  (a strip of frames) and icons (scaled up); all blocks,
                                  entities, effects and icons when no ID is given

options:
  --definitions <dir>   definitions folder (default: definitions)
  --out <dir>           preview folder (default: Saved/BlockPreviews)";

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
    words: Vec<String>,
}

fn run(args: Vec<String>) -> Result<(), String> {
    let options = parse_options(args)?;
    let content = content::load_content(&options.definitions_dir).map_err(|err| err.to_string())?;
    match options.words.split_first() {
        Some((command, rest)) if command == "validate" && rest.is_empty() => {
            println!(
                "OK: {} block types ({} variants), {} veins, {} features, {} biomes, {} precipitation kinds, {} weather types, {} weather effects, {} world types, {} entities, {} wearables, {} items, {} recipes, {} effects, {} icons",
                content.blocks().count(),
                content.variants().count(),
                content.veins().count(),
                content.features().count(),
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
            Ok(())
        }
        Some((command, ids)) if command == "preview" => preview(&content, ids, &options.out_dir),
        _ => Err(USAGE.to_string()),
    }
}

fn parse_options(args: Vec<String>) -> Result<Options, String> {
    let mut options =
        Options { definitions_dir: "definitions".into(), out_dir: "Saved/BlockPreviews".into(), words: Vec::new() };
    let mut args = args.into_iter();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--definitions" => options.definitions_dir = args.next().ok_or(USAGE)?.into(),
            "--out" => options.out_dir = args.next().ok_or(USAGE)?.into(),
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
    Creature { name: String, entity: &'a EntityType, look: Look },
}

fn preview(content: &Content, ids: &[String], out_dir: &Path) -> Result<(), String> {
    let subjects: Vec<Subject> = if ids.is_empty() {
        let blocks = content.variants().map(Subject::Block);
        let creatures = content.entities().map(|entity| Subject::Creature { name: entity.id.to_string(), entity, look: content.starting_look(entity) });
        let icons = content.icons().map(Subject::Icon);
        blocks.chain(creatures).chain(content.effects().map(Subject::Effect)).chain(icons).collect()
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
            Subject::Creature { name, .. } => name.clone(),
        };
        let path = out_dir.join(format!("{}.png", name.replace([':', '/'], "_")));
        match &subject {
            Subject::Block(variant) => write_block_preview(content, variant, &path)?,
            Subject::Effect(effect) => effect_preview::write_effect_png(content, effect, &path)?,
            Subject::Icon(icon) => preview::write_icon_png(icon, &path)?,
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
        .or_else(|| content.icon(id).map(Subject::Icon));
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
        .collect();
    Err(format!("no block, variant, entity, wearable, effect or icon '{id}', known: {}", known.join(", ")))
}

/// A block's preview, with its raised details when it has any.
fn write_block_preview(content: &Content, variant: &Variant, path: &Path) -> Result<(), String> {
    let base = variant.model.bake();
    let block = content.block_of(variant.id.as_str()).expect("a variant belongs to a block");
    match block.details.as_ref().map(|details| details.bake()) {
        Some(details) => preview::write_detailed_block_png(&detailed::DetailedBlock { base: &base, details: &details }, path),
        None => preview::write_block_png(&base, path),
    }
}
