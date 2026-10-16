//! Block types: read from `definitions/blocks/*.json`, checked, and assembled
//! into the variants the world places, each with its model.

mod assemble;
mod block_file;
mod block_type;
mod effects;
mod hardness;
mod light;

pub(crate) use assemble::assemble;
pub use block_type::{BlockId, BlockType, Variant, VariantId};
pub use effects::BlockEffects;
pub use hardness::Hardness;
pub use light::BlockLight;
