//! The game's definitions, embedded at build time by `build.rs`. Reducers
//! cannot read files, so the module carries its own copy, and publishes it
//! so every client bakes exactly the server's block models.

use std::sync::LazyLock;

use content::Content;
use spacetimedb::{ReducerContext, Table};

include!(concat!(env!("OUT_DIR"), "/definitions.rs"));

static CONTENT: LazyLock<Content> = LazyLock::new(|| {
    let files = DEFINITIONS.iter().map(|(path, text)| (path.to_string(), text.to_string()));
    content::parse_content(files).expect("definitions are checked at build time")
});

pub fn content() -> &'static Content {
    &CONTENT
}

/// One definition file of this module version, such as `blocks/stone.json`.
#[spacetimedb::table(accessor = definition_file, public)]
pub struct DefinitionFile {
    #[primary_key]
    pub path: String,
    pub text: String,
}

/// Makes the `definition_file` table match this module version's files.
pub fn publish_definition_files(ctx: &ReducerContext) {
    let stale: Vec<String> = ctx
        .db
        .definition_file()
        .iter()
        .map(|file| file.path)
        .filter(|path| !DEFINITIONS.iter().any(|(current, _)| current == path))
        .collect();
    for path in stale {
        ctx.db.definition_file().path().delete(&path);
    }
    for (path, text) in DEFINITIONS {
        let file = DefinitionFile { path: path.to_string(), text: text.to_string() };
        match ctx.db.definition_file().path().find(&file.path) {
            Some(existing) if existing.text == file.text => {}
            Some(_) => {
                ctx.db.definition_file().path().update(file);
            }
            None => {
                ctx.db.definition_file().insert(file);
            }
        }
    }
}
