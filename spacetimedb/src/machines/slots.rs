//! A placed machine's slots as its work reads them: which recipe its inputs take, whether a run's outputs fit, and
//! one run turning inputs into outputs.

use content::{IngredientCount, MachineRecipe, Opens, Power};
use spacetimedb::ReducerContext;

use super::{SlotRole, block_container, block_entity};
use crate::definitions::content;
use crate::items::{Container, ItemStack, all_fit, find_container, put_in, stacks_in, take_from};

/// A placed machine: what it is, and its containers by role.
pub(super) struct MachineSlots {
    machine: &'static content::Machine,
    containers: Vec<(SlotRole, Container)>,
}

impl MachineSlots {
    /// The machine placed as entity `entity`; `None` for an entity that is no machine, or no longer one in the
    /// definitions.
    pub fn of(ctx: &ReducerContext, entity: u64) -> Option<Self> {
        let Some(Opens::Machine(id)) = ctx.db.block_entity().id().find(entity)?.opens() else { return None };
        let machine = content().machine(id.as_str())?;
        let containers = ctx.db.block_container().entity().filter(entity).filter_map(|row| Some((row.role, find_container(ctx, row.container)?))).collect();
        Some(Self { machine, containers })
    }

    pub fn power(&self) -> Power {
        self.machine.power
    }

    /// The stacks in its slots of one role, by slot.
    pub fn stacks(&self, ctx: &ReducerContext, role: SlotRole) -> Vec<ItemStack> {
        self.containers.iter().filter(|(of, _)| *of == role).flat_map(|(_, container)| stacks_in(ctx, container.id)).collect()
    }

    /// The recipe its inputs take now (the first of its recipes in ID order), when that run's outputs fit.
    pub fn recipe_to_run(&self, ctx: &ReducerContext) -> Option<&'static MachineRecipe> {
        let inputs = self.stacks(ctx, SlotRole::Input);
        let recipe = content().match_machine(self.machine.id.as_str(), &counts(&inputs))?;
        self.outputs_fit(ctx, recipe).then_some(recipe)
    }

    /// Whether one run of a recipe can go now: it is this machine's, its inputs take it and its outputs fit.
    pub fn can_run(&self, ctx: &ReducerContext, recipe: &MachineRecipe) -> bool {
        let inputs = self.stacks(ctx, SlotRole::Input);
        recipe.machine == self.machine.id && recipe.takes(&counts(&inputs)) && self.outputs_fit(ctx, recipe)
    }

    /// One run of a recipe that can run (`can_run`): takes each input from the slot holding it and puts the outputs.
    pub fn run(&self, ctx: &ReducerContext, recipe: &MachineRecipe) {
        let inputs = self.stacks(ctx, SlotRole::Input);
        let Some(pairing) = pair(&recipe.inputs, &inputs, &mut vec![false; inputs.len()]) else {
            log::warn!("{} no longer takes its inputs; nothing made", recipe.id);
            return;
        };
        for (input, index) in recipe.inputs.iter().zip(pairing) {
            take_from(ctx, inputs[index].clone(), input.count);
        }
        let Some(output) = self.container(SlotRole::Output) else { return };
        for made in &recipe.outputs {
            if !matches!(put_in(ctx, output, &made.item, made.count, 0), Ok(0)) {
                log::warn!("{} made more {} than its output slots hold", recipe.id, made.item);
            }
        }
    }

    fn outputs_fit(&self, ctx: &ReducerContext, recipe: &MachineRecipe) -> bool {
        let outputs: Vec<(&str, u32)> = recipe.outputs.iter().map(|made| (made.item.as_str(), made.count)).collect();
        self.container(SlotRole::Output).is_some_and(|output| all_fit(ctx, output, &outputs))
    }

    fn container(&self, role: SlotRole) -> Option<&Container> {
        self.containers.iter().find(|(of, _)| *of == role).map(|(_, container)| container)
    }
}

/// Stacks as recipes read them: (item, count).
fn counts(stacks: &[ItemStack]) -> Vec<(&str, u32)> {
    stacks.iter().map(|stack| (stack.item.as_str(), stack.count)).collect()
}

/// Which stack each input takes from, in the inputs' order: each its own stack, holding one of its items at its count
/// or more (the pairing `MachineRecipe::takes` found exists). At most 9 of each, so trying them all is cheap.
fn pair(inputs: &[IngredientCount], stacks: &[ItemStack], used: &mut [bool]) -> Option<Vec<usize>> {
    let Some((input, rest)) = inputs.split_first() else { return Some(Vec::new()) };
    for (index, stack) in stacks.iter().enumerate() {
        if used[index] || !feeds(input, stack) {
            continue;
        }
        used[index] = true;
        if let Some(mut pairing) = pair(rest, stacks, used) {
            pairing.insert(0, index);
            return Some(pairing);
        }
        used[index] = false;
    }
    None
}

fn feeds(input: &IngredientCount, stack: &ItemStack) -> bool {
    input.ingredient.accepts(&stack.item) && stack.count >= input.count
}
