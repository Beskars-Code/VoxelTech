use serde::{Deserialize, Serialize};

use super::conditions::{Conditions, check_conditions};
use crate::Content;
use crate::content_id::ContentId;
use crate::model::parse_hex;
use crate::world::check::{check_variant, require};

/// Something that happens now and then in some weather, such as a lightning
/// strike or a tumbleweed rolling by. Where it may happen comes from `when`
/// and `during`; how it moves and draws comes from its `kind`.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct WeatherEffect {
    pub id: ContentId,
    pub name: String,
    #[serde(default)]
    pub when: Conditions,
    /// Weather type IDs it needs, such as thunderstorms for lightning: it happens as
    /// often as those weathers are present. Empty means any weather.
    #[serde(default)]
    pub during: Vec<ContentId>,
    /// How many happen per square kilometer per minute where every condition fully holds.
    pub per_minute: f32,
    /// How far from the player it can happen, in blocks.
    pub reach: f32,
    pub kind: EffectKind,
}

/// How an effect moves and draws. A new kind is a new variant here (its settings
/// and checks) plus the game code that draws it, registered under the same name.
/// The game gets the kind's name and its settings as JSON (`name_and_settings`).
#[derive(Deserialize, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum EffectKind {
    /// A bolt from the clouds to the ground, a flash, and thunder a moment later.
    Lightning(Lightning),
    /// A plant's model rolling and bouncing along the ground with the wind (tumbleweed).
    Roll(Roll),
}

#[derive(Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Lightning {
    /// Bolt color as `#rrggbb`.
    pub color: String,
}

#[derive(Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Roll {
    /// Variant of a plant block whose model rolls, such as `voxeltech:tumbleweed`.
    pub model: String,
    /// Seconds before it fades away.
    pub lifetime: f32,
    /// `[smallest, largest]` scale of the model.
    pub size: [f32; 2],
}

impl EffectKind {
    /// The kind's name as written in definition files, such as `roll`, and its settings as JSON text.
    pub fn name_and_settings(&self) -> (String, String) {
        let value = serde_json::to_value(self).expect("settings are plain data");
        let (name, settings) = value.as_object().and_then(|kind| kind.iter().next()).expect("one kind");
        (name.clone(), settings.to_string())
    }
}

pub(crate) fn parse_weather_effect(text: &str, content: &Content) -> Result<WeatherEffect, String> {
    let effect: WeatherEffect = serde_json::from_str(text).map_err(|err| err.to_string())?;
    require(!effect.name.trim().is_empty(), "'name' must not be empty")?;
    check_conditions(&effect.when, content)?;
    for id in &effect.during {
        require(content.weather_type(id.as_str()).is_some(), &format!("'during': there is no weather '{id}'"))?;
    }
    require((0.0..=1000.0).contains(&effect.per_minute), "'per_minute' must be from 0 to 1000")?;
    require((16.0..=20000.0).contains(&effect.reach), "'reach' must be from 16 to 20000 blocks")?;
    match &effect.kind {
        EffectKind::Lightning(lightning) => require(parse_hex(&lightning.color).is_some(), "'lightning.color' must be a '#rrggbb' color"),
        EffectKind::Roll(roll) => check_roll(roll, content),
    }?;
    Ok(effect)
}

fn check_roll(roll: &Roll, content: &Content) -> Result<(), String> {
    check_variant(&roll.model, content)?;
    let plant = content.block_of(&roll.model).is_some_and(|block| block.plant);
    require(plant, &format!("'roll.model': '{}' is not a plant block", roll.model))?;
    require((1.0..=300.0).contains(&roll.lifetime), "'roll.lifetime' must be from 1 to 300 seconds")?;
    let [small, large] = roll.size;
    require(small > 0.0 && small <= large && large <= 8.0, "'roll.size' must be [smallest, largest] with 0 < smallest <= largest <= 8")
}
