//! The effects a block plays: on and on while it is near (a torch's flame,
//! leaves falling), and once at each trigger (when it breaks).

use std::collections::BTreeMap;

use serde::Deserialize;

use crate::content_id::ContentId;
use crate::effects::{Effect, Trigger, default_effect};

/// A block's `effects` as written in its file: `ambient`, and one key per
/// trigger (`"break"`) naming the effect it plays once. Any other key is not a trigger, so it fails.
#[derive(Deserialize, Default)]
pub(crate) struct BlockEffectsFile {
    #[serde(default)]
    ambient: Vec<ContentId>,
    #[serde(flatten)]
    triggered: BTreeMap<Trigger, ContentId>,
}

/// A block's checked effects, by effect ID.
#[derive(Clone, Debug, Default)]
pub struct BlockEffects {
    /// Play on and on while the block is near the camera.
    pub ambient: Vec<ContentId>,
    /// The effect each trigger plays once: the block's own, or the default for that trigger (none for liquids).
    pub triggered: BTreeMap<Trigger, ContentId>,
}

impl BlockEffectsFile {
    /// `liquid` blocks play no default effects: water does not shatter.
    pub(crate) fn check(&self, effects: &BTreeMap<ContentId, Effect>, liquid: bool) -> Result<BlockEffects, String> {
        for id in &self.ambient {
            if !find(effects, id, "ambient")?.loops() {
                return Err(format!("'effects.ambient': '{id}' plays once, but ambient effects play on and on (every emitter 'per_second')"));
            }
        }
        let mut triggered = BTreeMap::new();
        for trigger in Trigger::ALL {
            let id = match self.triggered.get(&trigger) {
                Some(id) => Some(check_once(effects, id, trigger)?),
                None if liquid => None,
                None => default_effect(effects, trigger).map(|effect| effect.id.clone()),
            };
            triggered.extend(id.map(|id| (trigger, id)));
        }
        Ok(BlockEffects { ambient: self.ambient.clone(), triggered })
    }
}

fn check_once(effects: &BTreeMap<ContentId, Effect>, id: &ContentId, trigger: Trigger) -> Result<ContentId, String> {
    let field = trigger.name();
    if find(effects, id, field)?.loops() {
        return Err(format!("'effects.{field}': '{id}' plays on and on, but a trigger plays it once (every emitter a 'burst')"));
    }
    Ok(id.clone())
}

fn find<'a>(effects: &'a BTreeMap<ContentId, Effect>, id: &ContentId, field: &str) -> Result<&'a Effect, String> {
    effects.get(id).ok_or_else(|| format!("'effects.{field}': there is no effect '{id}' in definitions/effects"))
}
