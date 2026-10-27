//! Debugging tool: how many triangles the mesher makes around spawn (opaque
//! faces, see-through faces such as leaves, details shells, liquid surfaces) and how many plant
//! blocks are drawn as instances. Generates the chunks itself with the world
//! generator, so it needs no server. Use it before changing the mesher.
//!
//! For scale: real voxel geometry (every voxel face, merged by shape) measured
//! 19.6 million triangles for the 3 by 3 columns around spawn against 46
//! thousand flat ones, which is why the material draws the voxels instead.

mod horizon;

use std::collections::HashMap;
use std::path::PathBuf;
use std::process::ExitCode;

use content::Content;
use mesher::{Mesher, PADDED_SIDE};
use worldgen::generate::{GeneratedSection, Palette, WorldPlan};

const USAGE: &str = "usage: meshstat [--seed <n>] [--radius <chunks>] [--definitions <dir>]
       meshstat --horizon <range in blocks> [--pixel-error <px>] [--samples <per cell side>]
                [--surface-samples <per cell side>] [--above <blocks>]
                [--planet <radius in blocks>] [--near <blocks>] [--seed <n>]

Counts triangles in the chunk columns within <radius> (default 1, so 3 by 3) of spawn.
With --horizon, builds the far terrain tiles a camera <above> blocks (default 2) over spawn wants
within <range> (the game's voxel.Horizon.Distance, in blocks; 0 for the whole world), with the
game's defaults (--pixel-error 2, --samples 1, --surface-samples 1, --planet 150000, --near 384), and prints their cost per level.";

/// Blocks per section side.
const SIDE: i32 = 15;

struct Options {
    seed: u64,
    radius: i32,
    definitions_dir: PathBuf,
    horizon: Option<horizon::Options>,
}

/// Triangles of each mesh, summed over sections.
#[derive(Default)]
struct Counts {
    solid: usize,
    cutout: usize,
    details: usize,
    liquid: usize,
    plant_blocks: usize,
    /// Triangles of every plant instance (grass tufts, flowers, torches), each drawn as its kind's mesh.
    plant_triangles: usize,
    /// Triangles of each plant kind's mesh, by palette number, worked out once.
    plant_mesh_triangles: HashMap<u16, usize>,
    /// How many of each plant kind stand there, by palette number.
    plant_instances: HashMap<u16, usize>,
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
    let mut options = Options { seed: 7392935333446433019, radius: 1, definitions_dir: "definitions".into(), horizon: None };
    let mut far = horizon::Options { distance: 8000.0, pixel_error: 2.0, samples: 1, surface_samples: 1, above: 2.0, planet: 150_000.0, near: 384.0 };
    let mut wants_far = false;
    let mut args = args.into_iter();
    while let Some(name) = args.next() {
        let value = args.next().ok_or(USAGE)?;
        apply_option(&mut options, &mut far, &name, &value)?;
        wants_far |= name == "--horizon";
    }
    options.horizon = wants_far.then_some(far);
    Ok(options)
}

/// Applies one `--name value` pair: the general options here, the far terrain's below.
fn apply_option(options: &mut Options, far: &mut horizon::Options, name: &str, value: &str) -> Result<(), String> {
    match name {
        "--seed" => parse_into(&mut options.seed, value),
        "--radius" => parse_into(&mut options.radius, value),
        "--definitions" => {
            options.definitions_dir = value.into();
            Ok(())
        }
        _ => apply_far_option(far, name, value),
    }
}

/// The far terrain's range and detail.
fn apply_far_option(far: &mut horizon::Options, name: &str, value: &str) -> Result<(), String> {
    match name {
        "--horizon" => parse_into(&mut far.distance, value),
        "--pixel-error" => parse_into(&mut far.pixel_error, value),
        "--samples" => parse_into(&mut far.samples, value),
        "--surface-samples" => parse_into(&mut far.surface_samples, value),
        _ => apply_camera_option(far, name, value),
    }
}

/// Where the far terrain's camera stands and how big the planet and near terrain are.
fn apply_camera_option(far: &mut horizon::Options, name: &str, value: &str) -> Result<(), String> {
    match name {
        "--above" => parse_into(&mut far.above, value),
        "--planet" => parse_into(&mut far.planet, value),
        "--near" => parse_into(&mut far.near, value),
        _ => Err(USAGE.to_string()),
    }
}

/// Parses `value` into `slot`, or fails with the usage text.
fn parse_into<T: std::str::FromStr>(slot: &mut T, value: &str) -> Result<(), String> {
    *slot = value.parse().map_err(|_| USAGE)?;
    Ok(())
}

fn run(options: &Options) -> Result<(), String> {
    let content = content::load_content(&options.definitions_dir).map_err(|err| err.to_string())?;
    let entries = palette_entries(&content);
    let plan = WorldPlan::new(&content, content.home_world_type(), options.seed, &Palette::new(entries.clone()))?;
    let mesher = Mesher::new(&content, entries.iter().map(|(id, number)| (*number, id.clone())))?;
    if let Some(far) = &options.horizon {
        let palette: Vec<(u16, String)> = entries.iter().map(|(id, number)| (*number, id.clone())).collect();
        return horizon::run(&content, &palette, &plan, &mesher, options.seed, far);
    }
    let (spawn_x, spawn_z) = plan.find_spawn();
    let center = (spawn_x.div_euclid(i64::from(SIDE)) as i32, spawn_z.div_euclid(i64::from(SIDE)) as i32);
    // One chunk more on each side, so the measured sections have their neighbors.
    let sections = generate(&plan, center, options.radius + 1);
    let counts = count_around(&mesher, &sections, center, options.radius);
    print_counts(options, (spawn_x, spawn_z), &entries, &counts);
    Ok(())
}

/// The triangles of every section in the chunk columns within `radius` of `center`.
fn count_around(mesher: &Mesher, sections: &HashMap<(i32, i32, i32), Vec<u16>>, center: (i32, i32), radius: i32) -> Counts {
    let mut counts = Counts::default();
    for chunk_z in center.1 - radius..=center.1 + radius {
        for chunk_x in center.0 - radius..=center.0 + radius {
            let levels = sections.keys().filter(|key| (key.0, key.2) == (chunk_x, chunk_z)).map(|key| key.1);
            for level in levels.collect::<Vec<_>>() {
                let padded = padded_blocks(sections, (chunk_x, level, chunk_z));
                count_section(mesher, &padded, &mut counts);
            }
        }
    }
    counts
}

/// Prints the counts around `spawn`, then each plant kind with how many stand there and its mesh's triangles.
fn print_counts(options: &Options, (spawn_x, spawn_z): (i64, i64), entries: &[(String, u16)], counts: &Counts) {
    let side = 2 * options.radius + 1;
    println!("{side} by {side} chunk columns around spawn ({spawn_x}, {spawn_z}), seed {}:", options.seed);
    println!("  opaque face triangles:             {}", counts.solid);
    println!("  see-through face triangles:        {}", counts.cutout);
    println!("  details shell triangles:           {}", counts.details);
    println!("  liquid surface triangles:          {}", counts.liquid);
    println!("  plant blocks (drawn as instances): {}", counts.plant_blocks);
    println!("  plant instance triangles:          {}", counts.plant_triangles);
    let mut kinds: Vec<(&String, usize, usize)> = entries
        .iter()
        .filter_map(|(id, number)| Some((id, *counts.plant_instances.get(number)?, counts.plant_mesh_triangles[number])))
        .collect();
    kinds.sort_by_key(|&(_, instances, triangles)| std::cmp::Reverse(instances * triangles));
    for (id, instances, triangles) in kinds {
        println!("    {id}: {instances} x {triangles} triangles");
    }
}

/// Every variant numbered from 1 in ID order, like worldview: numbers only need to agree within one run.
fn palette_entries(content: &Content) -> Vec<(String, u16)> {
    content.variants().enumerate().map(|(index, variant)| (variant.id.as_str().to_string(), index as u16 + 1)).collect()
}

fn generate(plan: &WorldPlan, center: (i32, i32), radius: i32) -> HashMap<(i32, i32, i32), Vec<u16>> {
    let mut sections = HashMap::new();
    for chunk_z in center.1 - radius..=center.1 + radius {
        for chunk_x in center.0 - radius..=center.0 + radius {
            for GeneratedSection { chunk_x, chunk_z, level, mut blocks, parts, .. } in plan.generate_chunk(chunk_x, chunk_z) {
                // The game draws a plant taking several cells (tall grass) once, from its first cell; its other
                // cells hide no faces, like air, so counting them as air changes no other number.
                for part in parts {
                    blocks[usize::from(part.cell)] = 0;
                }
                sections.insert((chunk_x, i32::from(level), chunk_z), blocks);
            }
        }
    }
    sections
}

/// A section plus a one-block border from its neighbors, as the mesher wants it.
fn padded_blocks(sections: &HashMap<(i32, i32, i32), Vec<u16>>, (chunk_x, level, chunk_z): (i32, i32, i32)) -> Vec<u16> {
    let block = |x: i32, y: i32, z: i32| {
        let key = (x.div_euclid(SIDE), y.div_euclid(SIDE), z.div_euclid(SIDE));
        let index = x.rem_euclid(SIDE) + SIDE * (z.rem_euclid(SIDE) + SIDE * y.rem_euclid(SIDE));
        sections.get(&key).map_or(0, |blocks| blocks[index as usize])
    };
    let side = PADDED_SIDE as i32;
    let origin = (chunk_x * SIDE - 1, level * SIDE - 1, chunk_z * SIDE - 1);
    let mut padded = Vec::with_capacity(PADDED_SIDE.pow(3));
    for y in 0..side {
        for z in 0..side {
            for x in 0..side {
                padded.push(block(origin.0 + x, origin.1 + y, origin.2 + z));
            }
        }
    }
    padded
}

fn count_section(mesher: &Mesher, padded: &[u16], counts: &mut Counts) {
    let meshes = mesher.mesh(padded);
    counts.solid += (meshes.solid.indices.len() + meshes.lit.indices.len()) / 3;
    counts.cutout += meshes.cutout.indices.len() / 3;
    counts.details += meshes.details.indices.len() / 3;
    counts.liquid += meshes.liquid.indices.len() / 3;
    for number in inner_blocks(padded) {
        let triangles = *counts
            .plant_mesh_triangles
            .entry(number)
            .or_insert_with(|| mesher.plant_mesh(number).map_or(0, |mesh| mesh.indices.len() / 3));
        if triangles > 0 {
            *counts.plant_instances.entry(number).or_default() += 1;
            counts.plant_blocks += 1;
            counts.plant_triangles += triangles;
        }
    }
}

/// The section's own blocks in a padded section, without the border from its neighbors.
fn inner_blocks(padded: &[u16]) -> impl Iterator<Item = u16> + '_ {
    let inner = 1..PADDED_SIDE - 1;
    padded.iter().enumerate().filter_map(move |(index, &number)| {
        let (x, z, y) = (index % PADDED_SIDE, index / PADDED_SIDE % PADDED_SIDE, index / (PADDED_SIDE * PADDED_SIDE));
        (inner.contains(&x) && inner.contains(&y) && inner.contains(&z)).then_some(number)
    })
}
