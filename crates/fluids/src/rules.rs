//! The fluids and reactions of the definitions, numbered for fast lookups while flowing.

use content::{BlockId, Content, Fluid, VariantId};

/// One fluid, by its place in [`Rules`].
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct FluidKey(u16);

/// What one fluid turns into where it touches another.
struct Reaction {
    fluid: FluidKey,
    touching: FluidKey,
    source_becomes: VariantId,
    flowing_becomes: VariantId,
}

/// Every fluid and reaction of the definitions.
pub struct Rules {
    fluids: Vec<(BlockId, Fluid)>,
    reactions: Vec<Reaction>,
}

impl Rules {
    pub fn new(content: &Content) -> Self {
        let fluids: Vec<(BlockId, Fluid)> =
            content.fluids().map(|block| (block.id.clone(), block.fluid.clone().expect("fluids() lists fluids"))).collect();
        let key = |id: &BlockId| FluidKey(fluids.iter().position(|(fluid, _)| fluid == id).expect("reactions name fluids") as u16);
        let reactions = content
            .fluid_reactions()
            .map(|reaction| Reaction {
                fluid: key(&reaction.fluid),
                touching: key(&reaction.touching),
                source_becomes: reaction.source_becomes.clone(),
                flowing_becomes: reaction.flowing_becomes.clone(),
            })
            .collect();
        Self { fluids, reactions }
    }

    /// The key of the fluid whose block is `id`, or `None` when it is no fluid.
    pub fn key(&self, id: &str) -> Option<FluidKey> {
        self.fluids.iter().position(|(fluid, _)| fluid.as_str() == id).map(|index| FluidKey(index as u16))
    }

    /// The block of a fluid (`voxeltech:water`).
    pub fn block(&self, key: FluidKey) -> &BlockId {
        &self.fluids[usize::from(key.0)].0
    }

    pub fn fluid(&self, key: FluidKey) -> &Fluid {
        &self.fluids[usize::from(key.0)].1
    }

    /// What a cell of `fluid` touching `touching` turns into, as a source or not, when they react.
    pub(crate) fn reaction(&self, fluid: FluidKey, touching: FluidKey, source: bool) -> Option<&VariantId> {
        let reaction = self.reactions.iter().find(|reaction| reaction.fluid == fluid && reaction.touching == touching)?;
        Some(if source { &reaction.source_becomes } else { &reaction.flowing_becomes })
    }
}
