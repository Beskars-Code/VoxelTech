//! How every block variant takes part in the game's voxel lighting (the table the bridge hands the game), printed so
//! it can be checked by eye.

use content::Content;
use mesher::{LightKind, Mesher};

/// One line per variant, numbered from 1 in ID order (as meshstat and worldview number them): its light kind, how
/// many levels it filters, the block light it gives (red, green, blue), whether it stops the sky's column, and how
/// many of the shape's 512 cells are set.
pub fn print_light_blocks(content: &Content) -> Result<(), String> {
    let palette: Vec<(u16, String)> = content.variants().enumerate().map(|(index, variant)| (index as u16 + 1, variant.id.to_string())).collect();
    let mesher = Mesher::new(content, palette.clone())?;
    let blocks = mesher.light_blocks();
    for (number, id) in palette {
        let block = &blocks[usize::from(number)];
        let kind = match block.kind {
            LightKind::Clear => 0,
            LightKind::Cube => 1,
            LightKind::Partial => 2,
        };
        let [r, g, b] = block.emit;
        let cells: u32 = block.shape.iter().map(|word| word.count_ones()).sum();
        println!("{number:>4} {id:<44} kind {kind} filter {:>2} emit {r:>2},{g:>2},{b:>2} stops_sky {} cells {cells:>3}/512", block.filter, u8::from(block.stops_sky_column));
    }
    Ok(())
}
