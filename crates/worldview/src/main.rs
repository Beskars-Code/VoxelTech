//! worldview: draws maps of a world's generation with the generator's own
//! code, so terrain, biomes, caves and ores can be tuned without the game or
//! the server. Writes PNG layers and an index.html to browse them.
//! Run it from the repository root (see AGENTS.md).

mod rendering;
mod find;

mod page;
mod sample;

mod stats;
mod weather;

use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::time::Instant;

use content::Content;
use mesher::Mesher;
use serde_json::{Value, json};
use worldgen::generate::{Palette, WorldPlan};

use rendering::BlockColors;
use rendering::Image;
use rendering::{Context, Kind, LAYERS};
use sample::{Sample, View};

const USAGE: &str = "usage: worldview [--seed <n>] [--world <id>] [--definitions <dir>] [--out <dir>] [--at <x>,<z> ...] [--find <biome> ...] [--column <x>,<z> ...]

Draws the world's generation into <out>/index.html (default Saved/WorldView/Current).
--seed defaults to 1. Use the seed worldgen prints to see the server's world.
--at adds a 1 km view around a block position; repeat it for more views.
--find prints the dry spot of a biome (such as Beach) nearest to spawn and the way to the nearest water (repeat it for more), then stops.
--column prints a column's top block, first air, water and biome (repeat it for more), then stops.";

/// Map size in pixels for every view.
const PIXELS: usize = 1024;

struct Options {
    seed: u64,
    world: Option<String>,
    definitions_dir: PathBuf,
    out_dir: PathBuf,
    /// Extra 1 km views around these block positions.
    at: Vec<(i64, i64)>,
    /// Print where these biomes are nearest to spawn instead of drawing maps.
    finds: Vec<String>,
    /// Print these columns instead of drawing maps.
    columns: Vec<(i64, i64)>,
}

fn main() -> ExitCode {
    match parse_options(std::env::args().skip(1).collect()).and_then(|options| run(&options)) {
        Ok(()) => ExitCode::SUCCESS,
        Err(message) => {
            eprintln!("{message}");
            ExitCode::FAILURE
        }
    }
}

fn parse_options(args: Vec<String>) -> Result<Options, String> {
    let mut options =
        Options { seed: 1, world: None, definitions_dir: "definitions".into(), out_dir: "Saved/WorldView/Current".into(), at: Vec::new(), finds: Vec::new(), columns: Vec::new() };
    let mut args = args.into_iter();
    while let Some(arg) = args.next() {
        let value = args.next().ok_or(USAGE)?;
        apply_option(&mut options, &arg, value).ok_or(USAGE)?;
    }
    Ok(options)
}

/// Sets one `--name value` option; `None` for an unknown name or a bad value.
fn apply_option(options: &mut Options, name: &str, value: String) -> Option<()> {
    match name {
        "--seed" => options.seed = value.parse().ok()?,
        "--world" => options.world = Some(value),
        "--definitions" => options.definitions_dir = value.into(),
        "--out" => options.out_dir = value.into(),
        "--at" => options.at.push(parse_spot(&value)?),
        "--find" => options.finds.push(value),
        "--column" => options.columns.push(parse_spot(&value)?),
        _ => return None,
    }
    Some(())
}

/// `x,z` as two whole numbers.
fn parse_spot(value: &str) -> Option<(i64, i64)> {
    let (x, z) = value.split_once(',')?;
    Some((x.trim().parse().ok()?, z.trim().parse().ok()?))
}

/// One line per biome, from one plan: its spot, or `<biome>: <why not>`; fails after printing them all if one was not found.
fn find_biomes(plan: &WorldPlan, biomes: &[String]) -> Result<(), String> {
    let spawn = plan.find_spawn();
    let mut missing = 0;
    for biome in biomes {
        match find::find(plan, spawn, biome) {
            Ok(line) => println!("{line}"),
            Err(message) => {
                println!("{biome}: {message}");
                missing += 1;
            }
        }
    }
    if missing > 0 { Err(format!("{missing} of {} biomes not found", biomes.len())) } else { Ok(()) }
}

fn run(options: &Options) -> Result<(), String> {
    let started = Instant::now();
    let content = content::load_content(&options.definitions_dir).map_err(|err| err.to_string())?;
    let world_type = match &options.world {
        Some(id) => content.world_type(id).ok_or_else(|| format!("no world type '{id}'"))?,
        None => content.home_world_type(),
    };
    let entries = palette_entries(&content);
    let plan = WorldPlan::new(&content, world_type, options.seed, &Palette::new(entries.clone()))?;
    if !options.finds.is_empty() {
        return find_biomes(&plan, &options.finds);
    }
    if !options.columns.is_empty() {
        for &(x, z) in &options.columns {
            let column = plan.column(x, z);
            let fluid = column.fluid.map_or(String::new(), |fluid| {
                let material = entries.iter().find(|(_, number)| *number == fluid.body).map_or("fluid", |(id, _)| id.as_str());
                format!(", {material} up to y={}", fluid.top)
            });
            println!("{x}, {z}: top block y={}, first air y={}{fluid}, {}", column.top, column.visible_top() + 1, plan.biomes()[column.biome].name);
        }
        return Ok(());
    }
    let mesher = Mesher::new(&content, entries.iter().map(|(id, number)| (*number, id.clone())))?;
    let colors = BlockColors::new(&mesher, entries.len() as u16);
    std::fs::create_dir_all(&options.out_dir).map_err(|err| format!("{}: {err}", options.out_dir.display()))?;

    let spawn = plan.find_spawn();
    let whole = View { key: "world".into(), title: "Whole world".into(), center: (0, 0), span: i64::from(world_type.size), pixels: PIXELS, relief: 12.0 };
    let world_sample = Sample::take(&plan, whole);
    let peak = world_sample.highest_block();
    let mut views = vec![show(&plan, &colors, world_sample, &options.out_dir)?];
    for view in closer_views(spawn, peak).into_iter().chain(spot_views(&options.at)) {
        views.push(show(&plan, &colors, Sample::take(&plan, view), &options.out_dir)?);
    }
    let manifest = json!({
        "world": world_type.name,
        "seed": options.seed.to_string(),
        "seaLevel": plan.sea_level(),
        "height": plan.height(),
        "spawn": [spawn.0, spawn.1],
        "biomes": plan.biomes().iter().map(|kind| json!({ "name": kind.name, "color": hex(kind.map_color) })).collect::<Vec<_>>(),
        "landforms": plan.landforms().into_iter().map(|(name, color)| json!({ "name": name, "color": hex(color) })).collect::<Vec<_>>(),
        "views": views,
    });
    let data_scripts: Vec<String> = views.iter().filter_map(|view| view["data"].as_str().map(str::to_string)).collect();
    page::write_page(&options.out_dir, &manifest.to_string(), &data_scripts)?;
    let weather_started = Instant::now();
    if let Some(lines) = weather::weather_report(&content, world_type, options.seed, &Palette::new(entries))? {
        println!("{}\n  ({:.2?})", lines.join("\n"), weather_started.elapsed());
    }
    println!("{} in {:.2?}", options.out_dir.join("index.html").display(), started.elapsed());
    Ok(())
}

/// Every variant numbered from 1 in ID order. Maps only need the numbers to
/// agree within this run, so they need no server.
fn palette_entries(content: &Content) -> Vec<(String, u16)> {
    content.variants().enumerate().map(|(index, variant)| (variant.id.as_str().to_string(), index as u16 + 1)).collect()
}

/// Views closer in: around spawn, and around the world's highest peak (to judge mountains).
fn closer_views(spawn: (i64, i64), peak: (i64, i64)) -> [View; 3] {
    [
        View { key: "region".into(), title: "8 km around spawn".into(), center: spawn, span: 8192, pixels: PIXELS, relief: 2.0 },
        View { key: "spawn".into(), title: "1 km around spawn".into(), center: spawn, span: 1024, pixels: PIXELS, relief: 1.0 },
        View { key: "peak".into(), title: "8 km around the highest peak".into(), center: peak, span: 8192, pixels: PIXELS, relief: 2.0 },
    ]
}

/// One 1 km view per `--at` position.
fn spot_views(spots: &[(i64, i64)]) -> impl Iterator<Item = View> + '_ {
    spots.iter().enumerate().map(|(index, &(x, z))| View {
        key: format!("at{}", index + 1),
        title: format!("1 km around {x}, {z}"),
        center: (x, z),
        span: 1024,
        pixels: PIXELS,
        relief: 1.0,
    })
}

/// Draws one view, prints its numbers, and returns its manifest entry.
fn show(plan: &WorldPlan, colors: &BlockColors, sample: Sample, out: &Path) -> Result<Value, String> {
    let started = Instant::now();
    let context = Context { plan, sample: &sample, colors };
    let mut entry = draw_view(&context, out)?;
    let numbers = stats::view_stats(plan, &sample);
    println!("{} ({:.2?}): {}", sample.view.title, started.elapsed(), stats::summary(&numbers));
    entry["stats"] = numbers;
    Ok(entry)
}

/// Draws a view's layers, cross-section and hover data; returns its manifest entry.
fn draw_view(context: &Context, out: &Path) -> Result<Value, String> {
    let view = &context.sample.view;
    let mut layers = Vec::new();
    for layer in LAYERS.iter().filter(|layer| view.blocks_per_pixel() <= layer.max_blocks_per_pixel) {
        let file = format!("{}_{}.png", view.key, layer.key);
        (layer.draw)(context).write_png(&out.join(&file))?;
        let kind = if layer.kind == Kind::Base { "base" } else { "overlay" };
        layers.push(json!({ "key": layer.key, "title": layer.title, "kind": kind, "file": file }));
    }
    let section = format!("{}_section.png", view.key);
    rendering::cross_section(context.plan, context.sample, context.colors).write_png(&out.join(&section))?;
    let across = format!("{}_perspective.png", view.key);
    rendering::perspective(context.plan, context.sample, context.colors).write_png(&out.join(&across))?;
    // The page reads hover data as an embedded image: browsers block reading pixels of images opened from disk.
    let data = format!("{}_data.js", view.key);
    let png = hover_data(context).png_bytes()?;
    let script = format!("window.VIEW_DATA = window.VIEW_DATA || {{}};\nVIEW_DATA[{:?}] = \"data:image/png;base64,{}\";\n", view.key, base64(&png));
    std::fs::write(out.join(&data), script).map_err(|err| format!("{data}: {err}"))?;
    Ok(json!({
        "key": view.key, "title": view.title, "center": [view.center.0, view.center.1],
        "span": view.span, "pixels": view.pixels, "layers": layers, "section": section, "data": data,
    }))
}

/// Ground height in red and green, biome index in blue, for the page's hover readout.
fn hover_data(context: &Context) -> Image {
    let pixels = context
        .sample
        .columns
        .iter()
        .map(|column| [(column.top >> 8) as u8, column.top as u8, column.biome as u8, 255])
        .collect();
    Image::from_pixels(context.sample.view.pixels, context.sample.view.pixels, pixels)
}

fn base64(bytes: &[u8]) -> String {
    const ALPHABET: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut text = String::with_capacity(bytes.len().div_ceil(3) * 4);
    for chunk in bytes.chunks(3) {
        let triple = chunk.iter().enumerate().fold(0u32, |acc, (i, &byte)| acc | u32::from(byte) << (16 - 8 * i));
        for i in 0..4 {
            let digit = if i <= chunk.len() { ALPHABET[(triple >> (18 - 6 * i) & 63) as usize] } else { b'=' };
            text.push(char::from(digit));
        }
    }
    text
}

fn hex([r, g, b]: [u8; 3]) -> String {
    format!("#{r:02x}{g:02x}{b:02x}")
}
