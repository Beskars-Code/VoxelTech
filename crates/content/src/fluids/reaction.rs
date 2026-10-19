//! What happens where two fluids meet, from `definitions/fluid_reactions/*.json`: a cell of `fluid`
//! touching `touching` turns into a block (lava meeting water turns to rock).

use serde::Deserialize;

use crate::Content;
use crate::blocks::{BlockId, VariantId};
use crate::content_id::ContentId;

pub struct FluidReaction {
    pub id: ContentId,
    /// The fluid that turns into a block.
    pub fluid: BlockId,
    /// The fluid it meets.
    pub touching: BlockId,
    /// What a source of `fluid` becomes (a lava pool to basalt).
    pub source_becomes: VariantId,
    /// What a flowing or falling cell of `fluid` becomes (a lava stream to stone).
    pub flowing_becomes: VariantId,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ReactionFile {
    id: ContentId,
    fluid: String,
    touching: String,
    source_becomes: String,
    flowing_becomes: String,
}

pub(crate) fn parse_reaction(text: &str, content: &Content) -> Result<FluidReaction, String> {
    let file: ReactionFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    let fluid = fluid_named(&file.fluid, "fluid", content)?;
    let touching = fluid_named(&file.touching, "touching", content)?;
    if fluid == touching {
        return Err("'touching' must be another fluid than 'fluid'".to_string());
    }
    let source_becomes = solid_variant(&file.source_becomes, "source_becomes", content)?;
    let flowing_becomes = solid_variant(&file.flowing_becomes, "flowing_becomes", content)?;
    Ok(FluidReaction { id: file.id, fluid, touching, source_becomes, flowing_becomes })
}

fn fluid_named(id: &str, key: &str, content: &Content) -> Result<BlockId, String> {
    let block = content.block(id).filter(|block| block.fluid.is_some());
    block.map(|block| block.id.clone()).ok_or_else(|| format!("'{key}': there is no fluid '{id}'"))
}

/// A block variant that stands on its own: the fluid becomes something solid, never a plant or another fluid.
fn solid_variant(id: &str, key: &str, content: &Content) -> Result<VariantId, String> {
    let variant = content.variant(id).ok_or_else(|| format!("'{key}': there is no block variant '{id}'"))?;
    let block = content.block_of(id).expect("a variant belongs to a block");
    if block.passable || block.hangs() {
        return Err(format!("'{key}': '{id}' must be a solid block that hangs on nothing"));
    }
    Ok(variant.id.clone())
}
