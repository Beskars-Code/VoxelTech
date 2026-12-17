//! Server-free generation timing and canonical output for before/after comparisons.

use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::time::Instant;

use rayon::prelude::*;
use serde_json::json;
use worldgen::generate::{GeneratedSection, Palette, WorldPlan};

const USAGE: &str = "worldgen-benchmark --definitions DIR --seed U64 --threads N --samples N --columns N --at CX,CZ --output FILE.bin\n--at may repeat; defaults: definitions, seed 7392935333446433019, 1 thread, 7 samples, 16 columns around 0,0. Writes canonical FILE.bin and FILE.json.";

struct Options {
    definitions: PathBuf,
    seed: u64,
    threads: usize,
    samples: usize,
    columns: usize,
    centers: Vec<(i32, i32)>,
    output: Option<PathBuf>,
}

fn main() -> ExitCode {
    match parse_options().and_then(run) {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => { eprintln!("{error}"); ExitCode::FAILURE }
    }
}

fn parse_options() -> Result<Options, String> {
    let mut options = Options { definitions: "definitions".into(), seed: 7392935333446433019, threads: 1, samples: 7, columns: 16, centers: Vec::new(), output: None };
    let mut args = std::env::args().skip(1);
    while let Some(name) = args.next() {
        apply_option(&mut options, &name, args.next().ok_or(USAGE)?)?;
    }
    if options.centers.is_empty() { options.centers.push((0, 0)); }
    if options.output.is_none() { return Err(USAGE.into()); }
    Ok(options)
}

fn apply_option(options: &mut Options, name: &str, value: String) -> Result<(), String> {
    match name {
        "--definitions" => options.definitions = value.into(),
        "--output" => options.output = Some(value.into()),
        "--at" => {
            let (x, z) = value.split_once(',').ok_or(USAGE)?;
            options.centers.push((x.parse().map_err(|_| USAGE)?, z.parse().map_err(|_| USAGE)?));
        }
        _ => apply_number(options, name, &value)?,
    }
    Ok(())
}

fn apply_number(options: &mut Options, name: &str, value: &str) -> Result<(), String> {
    if name == "--seed" { options.seed = value.parse().map_err(|_| USAGE)?; return Ok(()); }
    let number: usize = value.parse().map_err(|_| USAGE)?;
    if number == 0 { return Err("threads, samples and columns must be positive".into()); }
    match name {
        "--threads" => options.threads = number,
        "--samples" => options.samples = number,
        "--columns" => options.columns = number,
        _ => return Err(USAGE.into()),
    }
    Ok(())
}

fn positions(options: &Options, plan: &WorldPlan) -> Result<Vec<(i32, i32)>, String> {
    let side = options.columns.isqrt() + usize::from(options.columns.isqrt().pow(2) < options.columns);
    let side = i32::try_from(side).map_err(|_| "too many columns")?;
    let mut positions = Vec::new();
    for &(cx, cz) in &options.centers {
        for index in 0..options.columns {
            let index = i32::try_from(index).map_err(|_| "too many columns")?;
            let x = cx.checked_add(index % side - side / 2).ok_or("chunk coordinate overflow")?;
            let z = cz.checked_add(index / side - side / 2).ok_or("chunk coordinate overflow")?;
            if !plan.contains_chunk(x, z) { return Err(format!("chunk {x},{z} is outside the world")); }
            positions.push((x, z));
        }
    }
    positions.sort_unstable();
    positions.dedup();
    Ok(positions)
}

fn generate(plan: &WorldPlan, positions: &[(i32, i32)], pool: &rayon::ThreadPool) -> Vec<GeneratedSection> {
    pool.install(|| positions.par_iter().flat_map_iter(|&(x, z)| plan.generate_chunk(x, z)).collect())
}

fn canonical(positions: &[(i32, i32)], sections: &mut [GeneratedSection]) -> Vec<u8> {
    sections.sort_unstable_by_key(|section| (section.chunk_x, section.chunk_z, section.level));
    let mut bytes = b"VWG-BENCH\x02".to_vec();
    bytes.extend_from_slice(&(positions.len() as u64).to_le_bytes());
    for &(x, z) in positions { bytes.extend_from_slice(&x.to_le_bytes()); bytes.extend_from_slice(&z.to_le_bytes()); }
    bytes.extend_from_slice(&(sections.len() as u64).to_le_bytes());
    for section in sections { encode_section(&mut bytes, section); }
    bytes
}

fn encode_section(bytes: &mut Vec<u8>, section: &mut GeneratedSection) {
    bytes.extend_from_slice(&section.chunk_x.to_le_bytes());
    bytes.extend_from_slice(&section.chunk_z.to_le_bytes());
    bytes.push(section.level);
    bytes.extend_from_slice(&(section.blocks.len() as u64).to_le_bytes());
    bytes.extend(section.blocks.iter().flat_map(|block| block.to_le_bytes()));
    section.parts.sort_unstable();
    bytes.extend_from_slice(&(section.parts.len() as u64).to_le_bytes());
    for part in &section.parts { bytes.extend_from_slice(&part.cell.to_le_bytes()); bytes.extend_from_slice(&part.part.to_le_bytes()); }
    section.facings.sort_unstable_by_key(|entry| entry.cell);
    bytes.extend_from_slice(&(section.facings.len() as u64).to_le_bytes());
    for entry in &section.facings { bytes.extend_from_slice(&entry.cell.to_le_bytes()); bytes.push(entry.facing.number()); }
}

fn run(options: Options) -> Result<(), String> {
    let output = options.output.as_deref().expect("required by parser");
    if output.extension().is_none_or(|extension| extension != "bin") { return Err("--output must have a .bin extension; its report uses .json".into()); }
    let content = content::load_content(&options.definitions).map_err(|error| error.to_string())?;
    let mut variants: Vec<_> = content.variants().map(|variant| variant.id.to_string()).collect();
    variants.sort_unstable();
    let palette = Palette::new(variants.into_iter().enumerate().map(|(index, id)| (id, index as u16 + 1)));
    let pool = rayon::ThreadPoolBuilder::new().num_threads(options.threads).build().map_err(|error| error.to_string())?;
    let start = Instant::now();
    let plan = pool.install(|| WorldPlan::new(&content, content.home_world_type(), options.seed, &palette))?;
    let plan_ms = start.elapsed().as_secs_f64() * 1000.0;
    let positions = positions(&options, &plan)?;
    drop(generate(&plan, &positions, &pool));
    let samples = measure(&plan, &positions, &pool, options.samples, output)?;
    let mut elapsed: Vec<_> = samples.iter().map(|sample| sample["generation_ms"].as_f64().expect("measured duration")).collect();
    elapsed.sort_by(f64::total_cmp);
    let median = (elapsed[(elapsed.len() - 1) / 2] + elapsed[elapsed.len() / 2]) / 2.0;
    let report = json!({"schema_version":1,"seed":options.seed.to_string(),"definitions":options.definitions,"threads":options.threads,"columns":options.columns,"positions":positions,"warmup_batches":1,"plan_ms":plan_ms,"samples":samples,"median_generation_ms":median,"output":output});
    std::fs::write(output.with_extension("json"), serde_json::to_vec_pretty(&report).map_err(|error| error.to_string())?).map_err(|error| error.to_string())?;
    println!("{} columns, {} workers: median {:.3} ms; {}", positions.len(), options.threads, median, output.display());
    Ok(())
}

fn measure(plan: &WorldPlan, positions: &[(i32, i32)], pool: &rayon::ThreadPool, count: usize, output: &Path) -> Result<Vec<serde_json::Value>, String> {
    if let Some(parent) = output.parent().filter(|path| !path.as_os_str().is_empty()) { std::fs::create_dir_all(parent).map_err(|error| error.to_string())?; }
    let mut samples = Vec::new();
    let mut expected = None;
    for sample in 0..count {
        let start = Instant::now();
        let mut sections = generate(plan, positions, pool);
        let generation_ms = start.elapsed().as_secs_f64() * 1000.0;
        let start = Instant::now();
        let bytes = canonical(positions, &mut sections);
        let payload_hash = format!("{:016x}", content::stable_hash(bytes.iter().copied()));
        let canonicalize_ms = start.elapsed().as_secs_f64() * 1000.0;
        if expected.as_ref().is_some_and(|value| value != &payload_hash) { return Err("generation output changed between samples".into()); }
        expected = Some(payload_hash.clone());
        let start = Instant::now();
        std::fs::write(output, &bytes).map_err(|error| error.to_string())?;
        let write_ms = start.elapsed().as_secs_f64() * 1000.0;
        let blocks: usize = sections.iter().map(|section| section.blocks.len()).sum();
        samples.push(json!({"sample":sample,"generation_ms":generation_ms,"canonicalize_ms":canonicalize_ms,"write_ms":write_ms,"sections":sections.len(),"blocks":blocks,"payload_fnv64":payload_hash}));
    }
    Ok(samples)
}
