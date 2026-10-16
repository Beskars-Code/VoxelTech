//! An effect: a few emitters that play together, either on and on (a torch's
//! flame) or once (a block breaking).

use serde::Deserialize;

use super::emitter::{Emitter, EmitterFile, Spawn};
use crate::content_id::ContentId;
use crate::world::check::require;

/// The most emitters one effect may have.
const MOST_EMITTERS: usize = 8;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct EffectFile {
    id: ContentId,
    name: String,
    #[serde(default)]
    default_for: Option<Trigger>,
    emitters: Vec<EmitterFile>,
}

/// A moment of the game that plays an effect once. A block names its own
/// (`effects` in its file); an effect may be the default every other block plays.
/// A new trigger is a new variant here (and in `ALL`), plus the game code that
/// plays it (`vt_effects_trigger` with its place in `ALL`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Trigger {
    /// The block disappears: broken, or replaced by air.
    Break,
}

impl Trigger {
    /// Every trigger, in the order the bridge numbers them.
    pub const ALL: [Trigger; 1] = [Trigger::Break];

    /// Its key in a block's `effects` and in `default_for`.
    pub fn name(self) -> &'static str {
        match self {
            Trigger::Break => "break",
        }
    }
}

pub struct Effect {
    pub id: ContentId,
    pub name: String,
    /// The trigger it plays for on every block that names no effect of its own.
    pub default_for: Option<Trigger>,
    /// Never empty: either every one spawns a steady stream, or every one a burst.
    pub emitters: Vec<Emitter>,
}

impl Effect {
    /// Whether it plays on and on (steady streams) rather than once (bursts).
    pub fn loops(&self) -> bool {
        matches!(self.emitters[0].spawn, Spawn::PerSecond(_))
    }
}

pub(crate) fn parse_effect(text: &str) -> Result<Effect, String> {
    let file: EffectFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!file.name.trim().is_empty(), "'name' must not be empty")?;
    require(
        (1..=MOST_EMITTERS).contains(&file.emitters.len()),
        &format!("'emitters' must list from 1 to {MOST_EMITTERS} emitters"),
    )?;
    let emitters = file
        .emitters
        .iter()
        .enumerate()
        .map(|(index, emitter)| emitter.check().map_err(|message| format!("emitter {}: {message}", index + 1)))
        .collect::<Result<Vec<_>, _>>()?;
    let effect = Effect { id: file.id, name: file.name, default_for: file.default_for, emitters };
    require(
        effect.emitters.iter().all(|emitter| matches!(emitter.spawn, Spawn::PerSecond(_)) == effect.loops()),
        "an effect plays on and on (every emitter has 'per_second') or once (every emitter has 'burst'), not both",
    )?;
    require(effect.default_for.is_none() || !effect.loops(), "'default_for' needs an effect that plays once (every emitter a 'burst')")?;
    Ok(effect)
}
