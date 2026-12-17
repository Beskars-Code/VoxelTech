//! Visual effects (`definitions/effects/*.json`): particles, small voxel shapes
//! that appear, move, fade and glow, such as a torch's flame and smoke or leaves
//! falling. Blocks name the effects they play; the game runs them
//! (`crates/effects`), the server only carries the files.

mod effect;
mod emitter;
mod response;
mod shape;

use std::collections::BTreeMap;

pub use effect::{Effect, Trigger};
pub use emitter::{Emitter, EmitterColors, Spawn};
pub use response::EmitterResponse;
pub(crate) use shape::ShapeFile;

use crate::content_error::ContentError;
use crate::content_id::ContentId;
use crate::insert_unique;

/// Every effect file, checked, with at most one default effect per trigger.
pub(crate) fn load_effects(files: Vec<(String, String)>) -> Result<BTreeMap<ContentId, Effect>, ContentError> {
    let mut effects = BTreeMap::new();
    for (label, text) in files {
        let effect = effect::parse_effect(&text).map_err(|message| ContentError::new(&label, message))?;
        if let Some(trigger) = effect.default_for
            && let Some(other) = default_effect(&effects, trigger)
        {
            let message = format!("'default_for': '{}' is already the default for '{}'", other.id, trigger.name());
            return Err(ContentError::new(&label, message));
        }
        insert_unique(&mut effects, effect.id.clone(), effect, &label)?;
    }
    Ok(effects)
}

/// The effect every block plays for `trigger` unless it names its own.
pub(crate) fn default_effect(effects: &BTreeMap<ContentId, Effect>, trigger: Trigger) -> Option<&Effect> {
    effects.values().find(|effect| effect.default_for == Some(trigger))
}
