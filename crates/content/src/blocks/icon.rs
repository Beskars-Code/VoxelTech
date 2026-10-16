//! How a block's item icon moves in the inventory, from its file's
//! `"icon": { "animation": "flicker" }`. A new kind of animation is one
//! variant here (and in `AnimationKind`) plus its frames in the picture crate.

use serde::Deserialize;

use super::light::BlockLight;
use crate::model::Rgb;

/// A block's `icon` as written in its file.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct IconFile {
    animation: AnimationKind,
}

#[derive(Deserialize, Clone, Copy)]
#[serde(rename_all = "snake_case")]
enum AnimationKind {
    Flicker,
}

/// How an item's icon loops through its frames, with what its frames need from the block.
#[derive(Clone, Debug)]
pub enum IconAnimation {
    /// The light's glowing colors dim and brighten like the block's flame in the world, by its light's `flicker`.
    Flicker { colors: Vec<Rgb>, amount: f32 },
}

impl IconFile {
    /// Checks the animation against the block's checked light.
    pub(crate) fn check(&self, light: Option<&BlockLight>) -> Result<IconAnimation, String> {
        match self.animation {
            AnimationKind::Flicker => flicker(light),
        }
    }
}

fn flicker(light: Option<&BlockLight>) -> Result<IconAnimation, String> {
    let light = light
        .filter(|light| !light.glow.is_empty() && light.flicker > 0.0)
        .ok_or("'icon': \"flicker\" needs a 'light' with 'glow' colors and a 'flicker' above 0")?;
    Ok(IconAnimation::Flicker { colors: light.glow.clone(), amount: light.flicker })
}
