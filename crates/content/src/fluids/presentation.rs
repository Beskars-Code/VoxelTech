use std::collections::BTreeMap;

use serde::Deserialize;

use crate::{ContentId, Effect};

/// Material motion in tile widths per second, and the brightness of molten surfaces.
#[derive(Clone, Copy, Debug, Deserialize)]
#[serde(default, deny_unknown_fields)]
pub struct FluidAppearance {
    pub scroll: [f32; 2],
    pub glow: f32,
    pub pulse: f32,
    pub molten: bool,
}

impl Default for FluidAppearance {
    fn default() -> Self {
        Self { scroll: [0.0; 2], glow: 1.0, pulse: 0.0, molten: false }
    }
}

impl FluidAppearance {
    pub(crate) fn check(self) -> Result<Self, String> {
        if self.scroll.iter().any(|speed| !speed.is_finite() || speed.abs() > 1.0) {
            return Err("'appearance.scroll' must contain two speeds from -1 to 1".into());
        }
        if !(0.0..=2.0).contains(&self.glow) || !(0.0..=1.0).contains(&self.pulse) {
            return Err("'appearance.glow' must be from 0 to 2, and 'appearance.pulse' from 0 to 1".into());
        }
        Ok(self)
    }

    /// One data texel per atlas tile. Zero scroll is exactly byte 128.
    pub fn texel(self) -> [u8; 4] {
        let speed = |value: f32| (128.0 + value * 127.0).round() as u8;
        let pulse = (self.pulse * 127.0).round() as u8;
        [speed(self.scroll[0]), speed(self.scroll[1]), (self.glow * 127.0).round() as u8, pulse | (u8::from(self.molten) << 7)]
    }
}

/// Effects chosen by the liquid, independent of its identity and flow rules.
#[derive(Clone, Debug, Deserialize)]
#[serde(default, deny_unknown_fields)]
pub struct FluidInteractions {
    pub contact: Option<ContentId>,
    pub waterfall: Option<ContentId>,
    /// Distance between wakes from a moving body, in blocks.
    pub spacing: f32,
    /// Minimum seconds between contacts from one body.
    pub interval: f32,
}

impl Default for FluidInteractions {
    fn default() -> Self {
        Self { contact: None, waterfall: None, spacing: 0.6, interval: 0.22 }
    }
}

impl FluidInteractions {
    pub(crate) fn check(self, effects: &BTreeMap<ContentId, Effect>) -> Result<Self, String> {
        if !(0.1..=8.0).contains(&self.spacing) || !(0.05..=5.0).contains(&self.interval) {
            return Err("'interactions.spacing' must be from 0.1 to 8 blocks, and 'interval' from 0.05 to 5 seconds".into());
        }
        check_effect(self.contact.as_ref(), effects, false, "contact")?;
        check_effect(self.waterfall.as_ref(), effects, true, "waterfall")?;
        Ok(self)
    }
}

fn check_effect(id: Option<&ContentId>, effects: &BTreeMap<ContentId, Effect>, ambient: bool, role: &str) -> Result<(), String> {
    let Some(id) = id else { return Ok(()) };
    let effect = effects.get(id).ok_or_else(|| format!("'interactions.{role}': no effect '{id}'"))?;
    if effect.loops() != ambient {
        return Err(format!("'interactions.{role}': '{id}' must use {} emitters", if ambient { "per_second" } else { "burst" }));
    }
    Ok(())
}
