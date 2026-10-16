//! An icon, from `definitions/icons/*.json`: rows of characters, each a
//! palette color, or `.` for a transparent pixel.

use std::collections::BTreeMap;

use serde::Deserialize;

use crate::content_id::ContentId;
use crate::model::{Rgb, parse_hex};

/// The most pixels an icon has across and down.
pub const LARGEST_ICON: usize = 16;

/// A transparent pixel in `pixels`.
const CLEAR: char = '.';

pub struct Icon {
    pub id: ContentId,
    pub width: usize,
    pub height: usize,
    /// RGBA8 pixels, row by row from the top left; a transparent one is all zeros.
    pub rgba: Vec<u8>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct IconFile {
    id: ContentId,
    pixels: Vec<String>,
    palette: BTreeMap<char, String>,
}

pub(crate) fn parse_icon(text: &str) -> Result<Icon, String> {
    let file: IconFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    let width = icon_width(&file.pixels)?;
    let colors = parse_palette(&file.palette, &file.pixels)?;
    let mut rgba = Vec::with_capacity(width * file.pixels.len() * 4);
    for symbol in file.pixels.iter().flat_map(|row| row.chars()) {
        rgba.extend(pixel(symbol, &colors)?);
    }
    Ok(Icon { id: file.id, width, height: file.pixels.len(), rgba })
}

/// 1 to 16 rows, all with the same 1 to 16 characters.
fn icon_width(rows: &[String]) -> Result<usize, String> {
    if !(1..=LARGEST_ICON).contains(&rows.len()) {
        return Err(format!("'pixels' must have 1 to {LARGEST_ICON} rows, found {}", rows.len()));
    }
    let width = rows[0].chars().count();
    if !(1..=LARGEST_ICON).contains(&width) || rows.iter().any(|row| row.chars().count() != width) {
        return Err(format!("every row of 'pixels' must have the same 1 to {LARGEST_ICON} characters ('.' for a transparent pixel)"));
    }
    Ok(width)
}

/// Every palette character other than `.`, used in the pixels, naming a `#rrggbb` color.
fn parse_palette(palette: &BTreeMap<char, String>, rows: &[String]) -> Result<BTreeMap<char, Rgb>, String> {
    let mut colors = BTreeMap::new();
    for (symbol, hex) in palette {
        if *symbol == CLEAR {
            return Err("'.' is a transparent pixel: it cannot be in 'palette'".to_string());
        }
        if !rows.iter().any(|row| row.contains(*symbol)) {
            return Err(format!("'{symbol}' in 'palette' is not used in 'pixels'"));
        }
        let rgb = parse_hex(hex).ok_or_else(|| format!("'{symbol}' in 'palette': '{hex}' is not a '#rrggbb' color"))?;
        colors.insert(*symbol, rgb);
    }
    Ok(colors)
}

fn pixel(symbol: char, colors: &BTreeMap<char, Rgb>) -> Result<[u8; 4], String> {
    if symbol == CLEAR {
        return Ok([0; 4]);
    }
    let [red, green, blue] = colors.get(&symbol).ok_or_else(|| format!("'{symbol}' in 'pixels' is not in 'palette'"))?;
    Ok([*red, *green, *blue, 255])
}
