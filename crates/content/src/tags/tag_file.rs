//! A tag file as written, in `definitions/item_tags/` or `definitions/block_tags/`.

use serde::Deserialize;

use crate::content_id::valid_id_part;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(super) struct TagFile {
    /// `namespace:path`, where the path may have parts split by `/` (`c:ores/iron`).
    pub id: String,
    /// What players read. Files adding to the same tag may each give it, the same.
    #[serde(default)]
    pub name: Option<String>,
    /// Members: item IDs (item tags), block or variant IDs (block tags; a block takes all its variants),
    /// or other tags of the same kind written `#namespace:path`.
    pub values: Vec<String>,
    /// Block tags only: also make the item tag with the same ID, from these blocks' items.
    #[serde(default)]
    pub items: bool,
}

pub(super) fn read_tag_file(text: &str) -> Result<TagFile, String> {
    let file: TagFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    check_tag_id(&file.id)?;
    if file.name.as_deref().is_some_and(|name| name.trim().is_empty()) {
        return Err("'name' must not be empty: leave it out for a tag players do not see".to_string());
    }
    for value in &file.values {
        if let Some(tag) = value.strip_prefix('#') {
            check_tag_id(tag).map_err(|message| format!("'values': {message}"))?;
        }
    }
    Ok(file)
}

/// `namespace:path` with lowercase letters, digits and underscores, the path's parts split by `/`.
pub(super) fn check_tag_id(id: &str) -> Result<(), String> {
    let valid = id.split_once(':').is_some_and(|(namespace, path)| valid_id_part(namespace) && path.split('/').all(valid_id_part));
    if valid {
        return Ok(());
    }
    Err(format!("'{id}' is not a valid tag ID: use 'namespace:path' (like 'c:ores/iron') with lowercase letters, digits and underscores"))
}
