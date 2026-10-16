//! A creature's stats (health, energy, hydration): values the server keeps
//! for each creature of that type, from 0 to their `max`, shown as bars with
//! an icon.

use serde::Deserialize;

use crate::Content;
use crate::content_id::{ContentId, valid_id_part};
use crate::model::{Rgb, parse_hex};

pub struct Stat {
    /// Unique among the creature's stats, such as `health`; the server's rows name it.
    pub id: String,
    pub name: String,
    /// The most it holds; a new creature starts full.
    pub max: f32,
    /// The icon beside its bar.
    pub icon: ContentId,
    /// Its bar's color.
    pub color: Rgb,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(super) struct StatFile {
    id: String,
    name: String,
    max: f32,
    icon: ContentId,
    color: String,
}

pub(super) fn parse_stats(files: Vec<StatFile>, content: &Content) -> Result<Vec<Stat>, String> {
    let mut stats: Vec<Stat> = Vec::new();
    for file in files {
        let id = file.id.clone();
        let stat = parse_stat(file, &stats, content).map_err(|message| format!("stat '{id}': {message}"))?;
        stats.push(stat);
    }
    Ok(stats)
}

fn parse_stat(file: StatFile, earlier: &[Stat], content: &Content) -> Result<Stat, String> {
    check_names(&file, earlier)?;
    if !(file.max.is_finite() && file.max > 0.0) {
        return Err(format!("'max' must be above 0, found {}", file.max));
    }
    content.icon(file.icon.as_str()).ok_or_else(|| format!("there is no icon '{}'", file.icon))?;
    let color = parse_hex(&file.color).ok_or_else(|| format!("'color' must be a '#rrggbb' color, found '{}'", file.color))?;
    Ok(Stat { id: file.id, name: file.name, max: file.max, icon: file.icon, color })
}

/// An ID in lowercase letters, digits and underscores, used once, and a name.
fn check_names(file: &StatFile, earlier: &[Stat]) -> Result<(), String> {
    if !valid_id_part(&file.id) {
        return Err("'id' must use only lowercase letters, digits and underscores".to_string());
    }
    if earlier.iter().any(|stat| stat.id == file.id) {
        return Err("listed twice".to_string());
    }
    if file.name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    Ok(())
}
