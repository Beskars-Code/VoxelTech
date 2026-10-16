//! What screens show about a world type's places: the names of its biomes.

use crate::gameplay::VtGameplay;
use crate::{VtText, text};

/// The name of biome `index` of world type `world_type` (the index the weather's
/// places give), or an empty text when there is no such world type or biome. It
/// lives as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live and `world_type` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_world_biome_name(gameplay: *const VtGameplay, world_type: VtText, index: u32) -> VtText {
    let content = &unsafe { &*gameplay }.content;
    let name = content
        .world_type(&unsafe { text(&world_type) })
        .and_then(|world| world.biomes.get(index as usize))
        .and_then(|biome| content.biome(biome.as_str()))
        .map_or("", |biome| biome.name.as_str());
    VtText { data: name.as_ptr(), length: name.len() }
}
