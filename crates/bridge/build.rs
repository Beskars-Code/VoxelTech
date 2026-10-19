//! Hashes the source files far terrain tiles come from, so the game's tile cache on disk
//! (`FVoxelHorizonCache`, through `vt_horizon_generator_hash`) changes its key whenever that code changes.

use std::fs;
use std::path::{Path, PathBuf};

/// What far tiles are made by: the world generator, the content it reads, the meshers, and the bridge glue that feeds them.
const SOURCES: [&str; 7] =
    ["../worldgen/src/lib.rs", "../worldgen/src/generate", "../content/src", "../mesher/src", "../horizon/src", "src/horizon", "src/lib.rs"];

fn main() {
    let mut files = Vec::new();
    for source in SOURCES {
        println!("cargo:rerun-if-changed={source}");
        collect(Path::new(source), &mut files);
    }
    files.sort();
    let mut hash = 0xcbf2_9ce4_8422_2325;
    for file in &files {
        let text = fs::read(file).expect("read a far terrain source file");
        hash = fnv(hash, file.to_string_lossy().replace('\\', "/").as_bytes());
        hash = fnv(hash, &text.len().to_le_bytes());
        hash = fnv(hash, &text);
    }
    let out = PathBuf::from(std::env::var("OUT_DIR").expect("cargo sets OUT_DIR")).join("generator_hash.rs");
    fs::write(out, format!("pub const GENERATOR_HASH: u64 = {hash:#018x};\n")).expect("write the generator hash");
}

fn collect(path: &Path, files: &mut Vec<PathBuf>) {
    if path.is_file() {
        if path.extension().is_some_and(|extension| extension == "rs") {
            files.push(path.to_path_buf());
        }
        return;
    }
    for entry in fs::read_dir(path).expect("list a far terrain source folder") {
        collect(&entry.expect("read a far terrain source folder entry").path(), files);
    }
}

/// 64-bit FNV-1a: stable across Rust versions, unlike the standard library's hasher.
fn fnv(hash: u64, bytes: &[u8]) -> u64 {
    bytes.iter().fold(hash, |hash, byte| (hash ^ u64::from(*byte)).wrapping_mul(0x0100_0000_01b3))
}
