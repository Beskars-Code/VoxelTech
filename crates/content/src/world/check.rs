//! Small checks shared by the world, vein and tree definitions.

use crate::Content;

pub(crate) fn require(condition: bool, message: &str) -> Result<(), String> {
    if condition { Ok(()) } else { Err(message.to_string()) }
}

/// A `[low, high]` pair with `min <= low <= high <= max`.
pub(crate) fn check_range(field: &str, [low, high]: [u32; 2], min: u32, max: u32) -> Result<(), String> {
    require(
        min <= low && low <= high && high <= max,
        &format!("'{field}' must be [low, high] with {min} <= low <= high <= {max}, found [{low}, {high}]"),
    )
}

/// Each `(name, length)` must be a finite number of blocks, at least `min`. `group` prefixes the name in the message.
pub(crate) fn check_lengths(group: &str, lengths: &[(&str, f32)], min: f32) -> Result<(), String> {
    for &(name, length) in lengths {
        require(length.is_finite() && length >= min, &format!("'{group}{name}' must be at least {min} blocks"))?;
    }
    Ok(())
}

pub(crate) fn check_chance(field: &str, chance: f32) -> Result<(), String> {
    require((0.0..=1.0).contains(&chance), &format!("'{field}' must be from 0 to 1, found {chance}"))
}

/// The ID must name a placeable variant, such as `voxeltech:log/oak` or `voxeltech:stone`.
pub(crate) fn check_variant(id: &str, content: &Content) -> Result<(), String> {
    if content.variant(id).is_some() {
        return Ok(());
    }
    let hint = match content.block(id) {
        Some(block) if block.variants.len() > 1 => format!(", pick one of its variants such as '{}'", block.variants[0].id),
        _ => String::new(),
    };
    Err(format!("there is no block variant '{id}'{hint}"))
}
