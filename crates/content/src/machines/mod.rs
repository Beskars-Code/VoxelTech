//! Machines, from `definitions/machines/*.json`: what a placed block that works
//! by itself (a furnace) holds and what drives it. A block opens one with
//! `"opens": { "machine": "<id>" }`; its recipes are recipe files naming it
//! (`recipes/machine_recipe.rs`). The server runs machines
//! (`spacetimedb/src/machines/`). A new way to power one (an anvil the player
//! hits, steam, electricity) is a new `Power` variant.

use serde::Deserialize;

use crate::content_id::ContentId;

/// The most slots of one role (input, output, fuel) a machine has.
const MOST_SLOTS: u32 = 9;

pub struct Machine {
    pub id: ContentId,
    pub name: String,
    /// How many input slots it has.
    pub inputs: u32,
    /// How many output slots it has.
    pub outputs: u32,
    pub power: Power,
}

/// What drives a machine.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Power {
    /// It burns items with `fuel` from this many fuel slots: `{ "fuel": 1 }`.
    Fuel(u32),
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct MachineFile {
    id: ContentId,
    name: String,
    inputs: u32,
    outputs: u32,
    power: Power,
}

pub(crate) fn parse_machine(text: &str) -> Result<Machine, String> {
    let file: MachineFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    if file.name.trim().is_empty() {
        return Err("'name' must not be empty".to_string());
    }
    let power = match file.power {
        Power::Fuel(slots) => ("power.fuel", slots),
    };
    for (field, slots) in [("inputs", file.inputs), ("outputs", file.outputs), power] {
        if !(1..=MOST_SLOTS).contains(&slots) {
            return Err(format!("'{field}' must be from 1 to {MOST_SLOTS} slots, found {slots}"));
        }
    }
    Ok(Machine { id: file.id, name: file.name, inputs: file.inputs, outputs: file.outputs, power: file.power })
}
