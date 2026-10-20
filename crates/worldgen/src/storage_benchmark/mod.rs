//! Exercises the real journal and confirmed server writes in a disposable database.
use std::{fs, io::Write, path::PathBuf, process::Command, time::Instant};
use spacetimedb_sdk::DbContext;
use worldgen::generate::WorldPlan;
use crate::{columns, server};

pub fn run(args: Vec<String>) -> Result<(), String> {
    let mut options = Options::parse(args)?;
    options.isolate()?;
    let conn = server::connect(&options.server, &options.database, server::owner_token()?)?;
    let outcome = measure(&conn, &options);
    let _ = conn.disconnect();
    outcome
}

struct Options { server: String, database: String, output: PathBuf, rounds: usize }
impl Options {
    fn parse(args: Vec<String>) -> Result<Self, String> {
        let mut args = args.into_iter().filter(|arg| arg != "--benchmark-storage");
        let mut options = Self { server: String::new(), database: String::new(), output: PathBuf::new(), rounds: 7 };
        while let Some(flag) = args.next() {
            let value = args.next().ok_or_else(|| format!("missing value for {flag}"))?;
            options.set(&flag, value)?;
        }
        options.check()?;
        Ok(options)
    }
    fn set(&mut self, flag: &str, value: String) -> Result<(), String> {
        match flag {
            "--server" => self.server = value,
            "--database" => self.database = value,
            "--output" => self.output = value.into(),
            "--rounds" => self.rounds = value.parse().map_err(|_| "invalid rounds")?,
            _ => return Err(format!("unknown storage benchmark option {flag}")),
        }
        Ok(())
    }
    fn isolate(&mut self) -> Result<(), String> {
        self.output = std::path::absolute(&self.output).map_err(|e| e.to_string())?;
        if self.output.extension().is_none_or(|extension| extension != "csv") { return Err("storage output must end in .csv".into()); }
        let directory = self.output.with_extension("workspace");
        if self.output.exists() || self.output.with_extension("bin").exists() || directory.exists() {
            return Err("benchmark output or workspace already exists; choose a new output path".into());
        }
        let parent = directory.parent().ok_or("benchmark workspace has no parent directory")?;
        fs::create_dir_all(parent).map_err(|e| e.to_string())?;
        fs::create_dir(&directory).map_err(|e| format!("could not exclusively claim benchmark workspace: {e}"))?;
        std::env::set_current_dir(directory).map_err(|e| e.to_string())
    }
    fn check(&self) -> Result<(), String> {
        if self.server != "http://127.0.0.1:3000" { return Err("storage benchmarks require the local server explicitly".into()); }
        if !self.database.starts_with("voxeltech-bench-") { return Err("storage benchmarks require a disposable voxeltech-bench-* database".into()); }
        if self.output.as_os_str().is_empty() { return Err("--output is required".into()); }
        if !(1..=20).contains(&self.rounds) { return Err("--rounds must be 1..20".into()); }
        Ok(())
    }
}

fn measure(conn: &crate::module_bindings::DbConnection, options: &Options) -> Result<(), String> {
    let world = server::published_world(conn)?;
    require_fresh_database(options)?;
    let plan = WorldPlan::new(&world.content, world.content.home_world_type(), world.seed, &world.palette)?;
    columns::journal::resume(conn, &world, false)?;
    let mut report = String::from("round,columns,sections,elapsed_ms\n");
    let mut payload = Vec::new();
    for round in 0..options.rounds {
        let positions: Vec<_> = (0..16).map(|i| (i - 8, round as i32 - 4)).collect();
        let started = Instant::now();
        let (count, sections) = columns::store(conn, &plan, &world, &positions)?;
        let elapsed = started.elapsed().as_secs_f64() * 1000.0;
        if count != positions.len() { return Err("benchmark database already contains measured columns; use a fresh database".into()); }
        report.push_str(&format!("{round},{count},{sections},{elapsed:.6}\n"));
        println!("storage round {round}: {count} columns, {sections} sections, {elapsed:.2} ms");
        append_columns(conn, world.world_id, &positions, &mut payload)?;
    }
    fs::write(&options.output, report).map_err(|e| e.to_string())?;
    fs::write(options.output.with_extension("bin"), payload).map_err(|e| e.to_string())
}

fn require_fresh_database(options: &Options) -> Result<(), String> {
    for table in ["section", "generated_section"] {
        let output = Command::new("spacetime").args([
            "sql", "--no-config", "--server", &options.server, "--format", "json", &options.database,
            &format!("SELECT id FROM {table} LIMIT 1"),
        ]).output().map_err(|e| e.to_string())?;
        if !output.status.success() { return Err("could not verify the disposable database is empty".into()); }
        let tables: serde_json::Value = serde_json::from_slice(&output.stdout).map_err(|e| e.to_string())?;
        let rows = tables.get(0).and_then(|table| table.get("rows")).and_then(serde_json::Value::as_array)
            .ok_or("invalid freshness query response")?;
        if !rows.is_empty() { return Err("benchmark database is not empty; use a fresh database".into()); }
    }
    Ok(())
}

fn append_columns(conn: &crate::module_bindings::DbConnection, world_id: u32, positions: &[(i32, i32)], payload: &mut Vec<u8>) -> Result<(), String> {
    for &position in positions {
        let mut sections = server::column_sections(conn, world_id, position)?;
        sections.sort_by_key(|section| section.level);
        for mut s in sections {
            payload.write_all(&s.chunk_x.to_le_bytes()).map_err(|e| e.to_string())?;
            payload.extend(s.chunk_z.to_le_bytes()); payload.push(s.level);
            payload.extend((s.blocks.len() as u32).to_le_bytes());
            for block in s.blocks { payload.extend(block.to_le_bytes()); }
            s.parts.sort(); payload.extend((s.parts.len() as u32).to_le_bytes());
            for part in s.parts { payload.extend(part.cell.to_le_bytes()); payload.extend(part.part.to_le_bytes()); }
        }
    }
    Ok(())
}
