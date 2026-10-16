//! Palette numbers for block variants, shared by every world. Sections store
//! these numbers instead of variant IDs. 0 is air and has no row.

use spacetimedb::{ReducerContext, Table};

use crate::definitions::content;

/// Numbers are never changed or reused, so a saved section keeps its meaning
/// when variants are added or removed from the definitions.
#[spacetimedb::table(accessor = block_palette, public)]
pub struct BlockPalette {
    #[primary_key]
    pub number: u16,
    #[unique]
    pub variant: String,
}

/// Gives every variant that has no number yet the next free one.
pub fn sync_block_palette(ctx: &ReducerContext) -> Result<(), String> {
    let mut highest = highest_number(ctx);
    for variant in content().variants() {
        let id = variant.id.as_str().to_string();
        if ctx.db.block_palette().variant().find(&id).is_some() {
            continue;
        }
        highest = highest.checked_add(1).ok_or("the block palette is full")?;
        ctx.db.block_palette().insert(BlockPalette { number: highest, variant: id });
    }
    Ok(())
}

/// Numbers run from 1 without gaps, so the highest is the row count.
pub fn highest_number(ctx: &ReducerContext) -> u16 {
    ctx.db.block_palette().count() as u16
}

/// The variant a palette number stands for, or `None` for air (0) and unknown numbers.
pub fn variant_of(ctx: &ReducerContext, number: u16) -> Option<String> {
    ctx.db.block_palette().number().find(number).map(|row| row.variant)
}

/// The palette number of a variant, once `sync_content` has given it one.
pub fn number_of(ctx: &ReducerContext, variant: &str) -> Option<u16> {
    ctx.db.block_palette().variant().find(variant.to_string()).map(|row| row.number)
}
