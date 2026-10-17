//! Embeds every file in `definitions/` into the module, and fails the build
//! when one is broken (the same check as `blocktool validate`).

use std::fmt::Write;
use std::path::Path;

fn main() {
    let dir = Path::new(env!("CARGO_MANIFEST_DIR")).join("../definitions");
    println!("cargo:rerun-if-changed={}", dir.display());
    if let Err(err) = content::load_content(&dir) {
        panic!("broken definition file: {err}");
    }
    let mut code = String::from("pub const DEFINITIONS: &[(&str, &str)] = &[\n");
    for path in content::definition_files(&dir).expect("listed above") {
        let relative = path.strip_prefix(&dir).expect("in definitions").to_string_lossy().replace('\\', "/");
        let absolute = path.canonicalize().expect("readable file");
        writeln!(code, "    ({:?}, include_str!({:?})),", relative, absolute).expect("write to string");
    }
    code.push_str("];\n");
    let out = Path::new(&std::env::var("OUT_DIR").expect("set by cargo")).join("definitions.rs");
    std::fs::write(out, code).expect("write definitions.rs");
}
