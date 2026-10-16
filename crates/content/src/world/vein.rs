use serde::Deserialize;

use super::check::{check_range, check_variant, require};
use crate::Content;
use crate::content_id::ContentId;

/// A GregTech-style ore vein: a wide, flat body of mixed ores in stone.
/// From bottom to top it holds `secondary`, then `between`, then `primary`
/// ore, with `sporadic` ore scattered through all of it.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Vein {
    pub id: ContentId,
    pub name: String,
    /// How often this vein is picked compared with the world's other veins.
    pub weight: u32,
    /// `[lowest, highest]` y of the vein's bottom.
    pub heights: [u32; 2],
    /// Height of the vein in blocks.
    pub thickness: u32,
    /// Distance from the vein's center to its edge, in blocks.
    pub radius: u32,
    /// Share of the stone inside the vein that becomes ore.
    pub density: f32,
    pub primary: String,
    pub secondary: String,
    pub between: String,
    pub sporadic: String,
}

pub(crate) fn parse_vein(text: &str, content: &Content) -> Result<Vein, String> {
    let vein: Vein = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!vein.name.trim().is_empty(), "'name' must not be empty")?;
    require(vein.weight > 0, "'weight' must be at least 1")?;
    check_range("heights", vein.heights, 1, u32::MAX)?;
    require((4..=16).contains(&vein.thickness), "'thickness' must be from 4 to 16")?;
    require((4..=64).contains(&vein.radius), "'radius' must be from 4 to 64")?;
    require(vein.density > 0.0 && vein.density <= 1.0, "'density' must be above 0 and at most 1")?;
    for variant in [&vein.primary, &vein.secondary, &vein.between, &vein.sporadic] {
        check_variant(variant, content)?;
    }
    Ok(vein)
}
