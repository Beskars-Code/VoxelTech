//! Block types: read from `definitions/blocks/*.json`, checked, and assembled
//! into the variants the world places, each with its model.

mod assemble;
mod block_file;
mod block_type;
mod effects;
mod facing;
mod footprint;
mod glow;
mod hardness;
mod icon;
mod light;
mod placement;
mod rotation;
mod surface;
mod uses;

pub(crate) use assemble::{AddedVariant, assemble};
pub(crate) use block_file::{BlockFile, ModelFile, VariantFile};
pub(crate) use effects::BlockEffectsFile;
pub(crate) use light::LightFile;
pub use block_type::{BlockId, BlockType, Variant, VariantId};
pub use effects::BlockEffects;
pub use facing::Facing;
pub use footprint::Footprint;
pub use glow::Glow;
pub(crate) use glow::GlowFile;
pub use hardness::Hardness;
pub use icon::IconAnimation;
pub use rotation::BlockRotation;
pub use light::BlockLight;
pub use surface::{Surface, SurfacePreset, Surfaces};
pub(crate) use surface::parse_preset;
pub use uses::Opens;
pub(crate) use uses::{check_fuel, check_uses};
