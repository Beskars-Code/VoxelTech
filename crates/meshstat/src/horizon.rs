//! `meshstat --horizon`: the far terrain a camera at spawn wants, picked with the game's own rule
//! (`horizon::select`) and built as the game builds it, round after round until nothing more is
//! wanted. Prints per level how many tiles, how long they took, how many generator columns they
//! read and how many quads they hold, so far terrain changes can be judged without the game.

use std::collections::HashMap;
use std::time::Instant;

use content::Content;
use horizon::{BUCKETS, Horizon, Planet, TileKey, View, WATER_BUCKET};
use mesher::Mesher;
use rayon::prelude::*;
use worldgen::generate::{QueryWork, WorldPlan};

pub struct Options {
    pub distance: f64,
    pub pixel_error: f64,
    pub samples: u32,
    /// Surface columns read along each side of a coarse cell besides its full samples; 1 reads none.
    pub surface_samples: u32,
    /// Blocks above the ground at spawn.
    pub above: f64,
    /// The planet's radius in blocks; 0 for a flat world.
    pub planet: f64,
    /// Near terrain's radius: tiles wholly inside it are not built, as in the game once near terrain is drawn.
    pub near: f64,
}

/// Parallel quad/surface bytes per resident slot; visibility lists and fade buffers are reported separately by UE.
const SLOT_BYTES: usize = 24;
const NODE_HEADER_SLOTS: usize = 3;

struct Built {
    heights: Option<[i32; 2]>,
    detail_error: i32,
    seconds: f64,
    /// Reading columns, spreading light, meshing.
    parts: [f64; 3],
    samples: usize,
    nodes: usize,
    counts: [usize; BUCKETS],
    slots: usize,
}

pub fn run(content: &Content, palette: &[(u16, String)], plan: &WorldPlan, mesher: &Mesher, seed: u64, options: &Options) -> Result<(), String> {
    let started = Instant::now();
    let horizon = Horizon::new(content, palette, seed, mesher)?;
    println!("far terrain generator ready in {:.2} s", started.elapsed().as_secs_f64());
    let (spawn_x, spawn_z) = plan.find_spawn();
    print_column_costs(plan, spawn_x, spawn_z);
    let ground = ground(plan, spawn_x, spawn_z);
    let view = View {
        camera: [spawn_x as f64 + 0.5, f64::from(ground) + options.above, spawn_z as f64 + 0.5],
        range: options.distance,
        // 1920 pixels wide with a 90 degree field of view, as the playtest captures.
        scale: 960.0,
        pixel_error: options.pixel_error,
        planet: Planet { radius: options.planet, flat: options.near, sea_level: f64::from(horizon.sea_level()) },
    };
    let covered = |key: &TileKey| {
        let (west, north) = key.origin();
        let corners = [(west, north), (west + key.side(), north), (west, north + key.side()), (west + key.side(), north + key.side())];
        corners.iter().all(|&(x, z)| (x as f64 - view.camera[0]).hypot(z as f64 - view.camera[2]) < options.near)
    };
    let mut built: HashMap<TileKey, Built> = HashMap::new();
    let wall = Instant::now();
    let mut rounds = 0;
    let wanted = loop {
        let wanted = horizon::select_with_metadata(&view, horizon.half_size(), horizon.height(), &|key| {
            let tile = built.get(&key)?;
            Some(horizon::TileMetadata { heights: tile.heights?, detail_error: tile.detail_error })
        });
        let missing: Vec<TileKey> =
            wanted.iter().map(|wanted| wanted.key).filter(|key| !built.contains_key(key) && !covered(key)).collect();
        if missing.is_empty() {
            break wanted;
        }
        rounds += 1;
        let results: Vec<(TileKey, Built)> = missing.par_iter().map(|&key| (key, build(&horizon, key, options))).collect();
        built.extend(results);
    };
    let wall = wall.elapsed().as_secs_f64();
    println!(
        "camera at spawn ({spawn_x}, {}, {spawn_z}), range {} blocks, {} px error, {} samples and {} surface samples per cell side, planet radius {}, near terrain {} blocks, seed {seed}:",
        view.camera[1], options.distance, options.pixel_error, options.samples, options.surface_samples, options.planet, options.near
    );
    print_levels(&built, &wanted);
    let cpu: f64 = built.values().map(|tile| tile.seconds).sum();
    println!(
        "built {} tiles in {rounds} rounds: {wall:.1} s on {} threads ({cpu:.1} s of work)",
        built.len(),
        rayon::current_num_threads()
    );
    Ok(())
}

fn build(horizon: &Horizon, key: TileKey, options: &Options) -> Built {
    let started = Instant::now();
    let mesh = horizon.build(key, &[], options.samples, options.surface_samples, &|| false).expect("never cancelled");
    let mut counts = [0; BUCKETS];
    let mut slots = 0;
    let mut heights: Option<[i32; 2]> = None;
    for node in &mesh.nodes {
        for (total, &count) in counts.iter_mut().zip(&node.counts) {
            *total += count as usize;
            slots += count as usize;
        }
        heights = Some(heights.map_or(node.heights, |[low, high]| [low.min(node.heights[0]), high.max(node.heights[1])]));
        slots += NODE_HEADER_SLOTS;
    }
    // A built tile with no faces still answers, so selection does not wait on it.
    let heights = Some(heights.unwrap_or([0, 0]));
    Built { heights, detail_error: mesh.detail_error, seconds: started.elapsed().as_secs_f64(), parts: mesh.seconds, samples: mesh.samples, nodes: mesh.nodes.len(), counts, slots }
}

fn print_levels(built: &HashMap<TileKey, Built>, wanted: &[horizon::Wanted]) {
    let drawn: Vec<TileKey> = wanted.iter().filter(|wanted| !wanted.split).map(|wanted| wanted.key).collect();
    println!("  level  tiles  drawn   ms/tile (read/light/mesh)  columns/tile  nodes  solid quads  water quads  drawn quads  MiB");
    let top = built.keys().map(|key| key.level).max().unwrap_or(0);
    let mut totals = (0usize, 0usize, 0usize);
    for level in (0..=top).rev() {
        let tiles: Vec<(&TileKey, &Built)> = built.iter().filter(|(key, _)| key.level == level).collect();
        if tiles.is_empty() {
            continue;
        }
        let count = tiles.len();
        let ms = tiles.iter().map(|(_, tile)| tile.seconds).sum::<f64>() * 1000.0 / count as f64;
        let part = |index: usize| tiles.iter().map(|(_, tile)| tile.parts[index]).sum::<f64>() * 1000.0 / count as f64;
        let columns = tiles.iter().map(|(_, tile)| tile.samples).sum::<usize>() / count;
        let nodes: usize = tiles.iter().map(|(_, tile)| tile.nodes).sum();
        let solid: usize = tiles.iter().map(|(_, tile)| tile.counts[..WATER_BUCKET].iter().sum::<usize>()).sum();
        let water: usize = tiles.iter().map(|(_, tile)| tile.counts[WATER_BUCKET]).sum();
        let shown: Vec<&&Built> = tiles.iter().filter(|(key, _)| drawn.contains(key)).map(|(_, tile)| tile).collect();
        let drawn_quads: usize = shown.iter().map(|tile| tile.counts.iter().sum::<usize>()).sum();
        let bytes: usize = tiles.iter().map(|(_, tile)| tile.slots * SLOT_BYTES).sum();
        totals = (totals.0 + solid + water, totals.1 + drawn_quads, totals.2 + bytes);
        println!(
            "  {level:>5}  {count:>5}  {:>5}  {ms:>8.1} ({:>6.1}/{:>5.1}/{:>5.1})  {columns:>12}  {nodes:>5}  {solid:>11}  {water:>11}  {drawn_quads:>11}  {:>5.1}",
            shown.len(),
            part(0),
            part(1),
            part(2),
            bytes as f64 / 1_048_576.0
        );
    }
    println!("  all quads {}, drawn {}, {:.1} MiB resident quad/surface data (excludes allocation slack, fades and visibility buffers)", totals.0, totals.1, totals.2 as f64 / 1_048_576.0);
}

/// What one chunk at spawn costs the generator on this thread, read three ways: generated whole (as stored on the
/// server), as 225 column queries sharing the chunk's trees, and as 225 independent column queries.
fn print_column_costs(plan: &WorldPlan, x: i64, z: i64) {
    let (chunk_x, chunk_z) = (x.div_euclid(15) as i32, z.div_euclid(15) as i32);
    let work = QueryWork::unlimited();
    let started = Instant::now();
    let sections = plan.generate_chunk(chunk_x, chunk_z);
    let whole = started.elapsed().as_secs_f64() * 1000.0;
    let started = Instant::now();
    let columns = plan.try_chunk_columns(chunk_x, chunk_z, &work).expect("unlimited query");
    for line in 0..225 {
        columns.try_column_runs(line, 4096, &work).expect("unlimited query");
    }
    let shared = started.elapsed().as_secs_f64() * 1000.0;
    let started = Instant::now();
    for line in 0..225i64 {
        plan.try_column_runs(i64::from(chunk_x) * 15 + line % 15, i64::from(chunk_z) * 15 + line / 15, 4096, &work).expect("unlimited query");
    }
    let alone = started.elapsed().as_secs_f64() * 1000.0;
    let started = Instant::now();
    for line in 0..225i64 {
        std::hint::black_box(plan.column(i64::from(chunk_x) * 15 + line % 15, i64::from(chunk_z) * 15 + line / 15));
    }
    let surface = started.elapsed().as_secs_f64() * 1000.0;
    let started = Instant::now();
    for line in 0..225 {
        columns.try_far_column_runs(line, 4096, &work).expect("unlimited query");
    }
    let far = started.elapsed().as_secs_f64() * 1000.0;
    let started = Instant::now();
    for line in 0..225i64 {
        plan.try_coarse_column_runs(i64::from(chunk_x) * 15 + line % 15, i64::from(chunk_z) * 15 + line / 15, 4096, &work).expect("unlimited query");
    }
    let coarse = started.elapsed().as_secs_f64() * 1000.0;
    println!("one chunk at spawn ({} sections), 225 columns on one thread:", sections.len());
    println!("  generated whole {whole:.1} ms; as columns sharing its trees {shared:.1} ms, alone {alone:.1} ms, surfaces only {surface:.1} ms");
    println!("  far terrain: exact columns {far:.1} ms, coarse columns {coarse:.1} ms");
}

/// The height just above the highest solid block of a column.
fn ground(plan: &WorldPlan, x: i64, z: i64) -> i32 {
    let runs = plan.try_column_runs(x, z, 4096, &QueryWork::unlimited()).expect("unlimited query");
    runs.iter().rev().find(|run| run.number != 0).map_or(0, |run| run.top)
}
