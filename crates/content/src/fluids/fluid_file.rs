//! The JSON shape of a fluid file: how it flows, and how its world block looks (a block file's model,
//! light and effects). The block it makes is checked and assembled with the block files.

use std::collections::BTreeMap;

use serde::Deserialize;

use super::fluid::{FLOWING_AMOUNTS, Fluid};
use crate::blocks::{BlockEffectsFile, BlockFile, LightFile, ModelFile};
use super::{FluidAppearance, FluidInteractions};
use crate::{ContentId, Effect};

/// The longest a fluid may wait between steps of flowing, in milliseconds.
const SLOWEST_STEP_MS: u32 = 60_000;

/// The shortest, so a flood never asks the server for more than a few steps a second.
const FASTEST_STEP_MS: u32 = 100;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct FluidFile {
    id: String,
    name: String,
    flow: FlowFile,
    /// Drawn as a see-through surface with the water material (water), or as terrain faces (lava).
    #[serde(default)]
    see_through: bool,
    model: ModelFile,
    /// Light it gives off. Only a fluid drawn as terrain faces (not see-through) can 'glow'.
    #[serde(default)]
    light: Option<LightFile>,
    #[serde(default)]
    effects: BlockEffectsFile,
    #[serde(default)]
    appearance: FluidAppearance,
    #[serde(default)]
    interactions: FluidInteractions,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct FlowFile {
    drop: u8,
    step_ms: u32,
    #[serde(default)]
    renews: bool,
}

/// Reads a fluid file as the block file of its world block and the fluid it flows as.
pub(crate) fn read_fluid_file(text: &str, effects: &BTreeMap<ContentId, Effect>) -> Result<(BlockFile, Fluid), String> {
    let file: FluidFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    let FlowFile { drop, step_ms, renews } = file.flow;
    if !(1..=FLOWING_AMOUNTS).contains(&drop) {
        return Err(format!("'flow.drop' must be from 1 to {FLOWING_AMOUNTS}, found {drop}"));
    }
    if !(FASTEST_STEP_MS..=SLOWEST_STEP_MS).contains(&step_ms) {
        return Err(format!("'flow.step_ms' must be from {FASTEST_STEP_MS} to {SLOWEST_STEP_MS}, found {step_ms}"));
    }
    let fluid = Fluid {
        drop, step_ms, renews, see_through: file.see_through,
        appearance: file.appearance.check()?,
        interactions: file.interactions.check(effects)?,
    };
    let block = BlockFile {
        id: file.id,
        name: file.name,
        opaque: false,
        connects: false,
        plant: false,
        passable: None,
        hardness: None,
        size: None,
        model: file.model,
        details: None,
        glow: None,
        surface: None,
        blends_with: Vec::new(),
        random_rotation: false,
        rotation: Default::default(),
        light: file.light,
        effects: file.effects,
        placement: None,
        icon: None,
        harvest: None,
        // A fluid's cells are never broken: buckets take them up.
        drops: Some(Vec::new()),
        fuel: None,
        opens: None,
        variants: BTreeMap::new(),
    };
    Ok((block, fluid))
}
