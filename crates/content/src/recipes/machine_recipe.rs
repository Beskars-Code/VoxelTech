//! A machine's recipe, from a recipe file with `machine` instead of `station`
//! and a shape: items in the machine's input slots become items in its output
//! slots over some seconds, such as a furnace smelting copper ore into an ingot.

use serde::Deserialize;

use super::ingredient::Ingredient;
use super::recipe::{ItemCount, LONGEST_CRAFT_SECONDS, check_count};
use super::shape::{IngredientCount, assign};
use crate::Content;
use crate::content_id::ContentId;
use crate::items::{LARGEST_STACK, slot_limit};
use crate::machines::Machine;

#[derive(Debug)]
pub struct MachineRecipe {
    pub id: ContentId,
    /// The machine that makes it, such as `voxeltech:furnace`.
    pub machine: ContentId,
    /// What one run takes, each in its own input slot: an item or any item of a tag, and how many.
    pub inputs: Vec<IngredientCount>,
    /// What one run makes, each in its own output slot.
    pub outputs: Vec<ItemCount>,
    /// How long one run takes, above 0 and at most 600.
    pub seconds: f32,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct MachineRecipeFile {
    id: ContentId,
    machine: ContentId,
    inputs: Vec<ItemCount>,
    outputs: Vec<ItemCount>,
    seconds: f32,
}

impl MachineRecipe {
    /// Whether the machine's occupied input slots, as (item, count), hold what one run takes: each input in its
    /// own slot with at least its count, and nothing else.
    pub fn takes(&self, stacks: &[(&str, u32)]) -> bool {
        let fits = |input: &IngredientCount, (item, count): (&str, u32)| input.ingredient.accepts(item) && count >= input.count;
        stacks.len() == self.inputs.len() && assign(stacks, &self.inputs, &mut vec![false; self.inputs.len()], fits)
    }

    /// Whether some input slots filled for `other` (each input any of its items, at its count) would run this recipe.
    fn could_take(&self, other: &MachineRecipe) -> bool {
        let fits = |mine: &IngredientCount, theirs: &IngredientCount| {
            theirs.count >= mine.count && theirs.ingredient.items().iter().any(|item| mine.ingredient.accepts(item))
        };
        let theirs: Vec<&IngredientCount> = other.inputs.iter().collect();
        other.machine == self.machine && theirs.len() == self.inputs.len() && assign(&theirs, &self.inputs, &mut vec![false; self.inputs.len()], fits)
    }
}

pub(super) fn parse_machine_recipe(value: serde_json::Value, content: &Content) -> Result<MachineRecipe, String> {
    let file: MachineRecipeFile = serde_json::from_value(value).map_err(|err| err.to_string())?;
    build(file, content)
}

/// A machine recipe made from something other than a recipe file (a material's smelting).
pub(crate) fn make_machine_recipe(id: ContentId, machine: &str, inputs: Vec<ItemCount>, outputs: Vec<ItemCount>, seconds: f32, content: &Content) -> Result<MachineRecipe, String> {
    let machine = ContentId::try_from(machine.to_string())?;
    build(MachineRecipeFile { id, machine, inputs, outputs, seconds }, content)
}

fn build(file: MachineRecipeFile, content: &Content) -> Result<MachineRecipe, String> {
    let machine = content.machine(file.machine.as_str()).ok_or_else(|| format!("'machine': there is no machine '{}'", file.machine))?;
    check_slots_and_time(&file, machine)?;
    let inputs = check_inputs(&file.inputs, content)?;
    check_outputs(&file.outputs, content)?;
    Ok(MachineRecipe { id: file.id, machine: file.machine, inputs, outputs: file.outputs, seconds: file.seconds })
}

/// As many inputs and outputs as the machine has slots for (at least one of each), and a time it can take.
fn check_slots_and_time(file: &MachineRecipeFile, machine: &Machine) -> Result<(), String> {
    if !(1..=machine.inputs as usize).contains(&file.inputs.len()) {
        return Err(format!("'inputs' must list 1 to {} items, one per input slot of '{}'", machine.inputs, machine.id));
    }
    if !(1..=machine.outputs as usize).contains(&file.outputs.len()) {
        return Err(format!("'outputs' must list 1 to {} items, one per output slot of '{}'", machine.outputs, machine.id));
    }
    if !(file.seconds > 0.0 && file.seconds <= LONGEST_CRAFT_SECONDS) {
        return Err(format!("'seconds' must be above 0 and at most {LONGEST_CRAFT_SECONDS}, found {}", file.seconds));
    }
    Ok(())
}

fn check_inputs(entries: &[ItemCount], content: &Content) -> Result<Vec<IngredientCount>, String> {
    let mut inputs = Vec::new();
    for (index, entry) in entries.iter().enumerate() {
        inputs.push(check_input(entry, &entries[..index], content).map_err(|message| format!("input {}: {message}", index + 1))?);
    }
    Ok(inputs)
}

fn check_outputs(entries: &[ItemCount], content: &Content) -> Result<(), String> {
    for (index, entry) in entries.iter().enumerate() {
        check_count(entry, content).map_err(|message| format!("output {}: {message}", index + 1))?;
    }
    Ok(())
}

/// An item or tag listed once, at a count one slot of each of its items holds.
fn check_input(entry: &ItemCount, earlier: &[ItemCount], content: &Content) -> Result<IngredientCount, String> {
    let ingredient = Ingredient::parse(&entry.item, content)?;
    if earlier.iter().any(|known| known.item == entry.item) {
        return Err(format!("'{}' is listed twice: list it once with the total count", entry.item));
    }
    let most = ingredient.items().iter().filter_map(|item| content.item(item)).map(|item| slot_limit(item.stacking, LARGEST_STACK)).min().unwrap_or(1);
    if !(1..=most).contains(&entry.count) {
        return Err(format!("'count' must be from 1 to {most} (what one slot of '{}' holds), found {}", entry.item, entry.count));
    }
    Ok(IngredientCount { ingredient, count: entry.count })
}

/// Refuses a machine recipe that the input slots filled for a later one of the same machine would run instead: a
/// machine runs the first matching recipe in ID order, so filling its slots for a recipe always runs that recipe.
pub(crate) fn check_hidden_machine_recipes(content: &Content) -> Result<(), String> {
    for recipe in content.machine_recipes() {
        let earlier = content.machine_recipes().take_while(|other| other.id != recipe.id);
        if let Some(other) = earlier.into_iter().find(|other| other.could_take(recipe)) {
            return Err(format!(
                "the input slots filled for recipe '{}' run '{}', which comes first in ID order: change one so their items differ",
                recipe.id, other.id
            ));
        }
    }
    Ok(())
}
