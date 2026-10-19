//! The cells flowing reads and writes in one run, by section: each stored section is read once and
//! written once at the end, however many of its cells changed. Every section it writes is marked
//! edited, like a player's change, so world generation never puts the old fluid back.

use std::cell::RefCell;
use std::collections::HashMap;

use content::WorldType;
use fluids::{Becomes, Cell, Cells, FluidCell, Rules};
use spacetimedb::{ReducerContext, Table};

use crate::block_palette::block_palette;
use crate::definitions::content;
use crate::world::section::{BLOCKS_PER_SECTION, Section, locate, section};

type SectionKey = (i32, i32, u8);

/// What each palette number is to a fluid, and the palette number of each variant flowing writes.
pub(super) struct FluidPalette {
    cells: Vec<Cell>,
    numbers: HashMap<&'static str, u16>,
}

impl FluidPalette {
    pub(super) fn new(ctx: &ReducerContext, rules: &Rules) -> Self {
        let by_variant: HashMap<&'static str, Cell> = content()
            .blocks()
            .flat_map(|block| block.variants.iter().map(move |variant| (variant.id.as_str(), cell_of(rules, block, variant))))
            .collect();
        let mut cells = vec![Cell::Closed; ctx.db.block_palette().count() as usize + 1];
        cells[0] = Cell::Open;
        let mut numbers = HashMap::new();
        for row in ctx.db.block_palette().iter() {
            let Some((&variant, &cell)) = by_variant.get_key_value(row.variant.as_str()) else { continue };
            if let Some(slot) = cells.get_mut(usize::from(row.number)) {
                *slot = cell;
            }
            numbers.insert(variant, row.number);
        }
        Self { cells, numbers }
    }

    fn cell(&self, number: u16) -> Cell {
        self.cells.get(usize::from(number)).copied().unwrap_or(Cell::Closed)
    }

    /// The palette number a change writes, or `None` when its variant has none yet (`sync_content` not run).
    fn number(&self, rules: &Rules, becomes: &Becomes) -> Option<u16> {
        match becomes {
            Becomes::Empty => Some(0),
            Becomes::Fluid(cell) => {
                let block = content().block(rules.block(cell.fluid).as_str())?;
                self.numbers.get(block.fluid_variant(cell.state)?.id.as_str()).copied()
            }
            Becomes::Block(variant) => self.numbers.get(variant.as_str()).copied(),
        }
    }
}

/// A fluid's cell, air or a lone plant that gives way (grass, a flower) as open, anything else as closed.
fn cell_of(rules: &Rules, block: &content::BlockType, variant: &content::Variant) -> Cell {
    if let (Some(fluid), Some(state)) = (rules.key(block.id.as_str()), variant.fluid) {
        return Cell::Fluid(FluidCell { fluid, state });
    }
    if block.gives_way() && block.footprint.parts() == 1 { Cell::Open } else { Cell::Closed }
}

/// One stored section as read, with the changes made to it this run.
struct Loaded {
    row: Option<Section>,
    changed: bool,
}

/// One world's cells for one run of flowing.
pub(super) struct Grid<'a> {
    ctx: &'a ReducerContext,
    world_id: u32,
    world_type: &'static WorldType,
    rules: &'a Rules,
    palette: &'a FluidPalette,
    sections: RefCell<HashMap<SectionKey, Loaded>>,
    /// Whether world generation stored each chunk column read so far: fluid never flows onto land not generated yet.
    generated: RefCell<HashMap<(i32, i32), bool>>,
}

impl<'a> Grid<'a> {
    pub(super) fn new(ctx: &'a ReducerContext, world_id: u32, world_type: &'static WorldType, rules: &'a Rules, palette: &'a FluidPalette) -> Self {
        Self { ctx, world_id, world_type, rules, palette, sections: RefCell::default(), generated: RefCell::default() }
    }

    /// Writes one change. Returns false when it cannot: outside the world, or its variant has no palette number.
    pub(super) fn apply(&self, at: [i64; 3], becomes: &Becomes) -> bool {
        let Some(number) = self.palette.number(self.rules, becomes) else { return false };
        if !self.writable(at) {
            return false;
        }
        let (key, index) = locate(at);
        let mut sections = self.sections.borrow_mut();
        let loaded = sections.entry(key).or_insert_with(|| self.read(key));
        let (chunk_x, chunk_z, level) = key;
        let row = loaded.row.get_or_insert_with(|| Section {
            id: 0,
            world_id: self.world_id,
            chunk_x,
            chunk_z,
            level,
            blocks: vec![0; BLOCKS_PER_SECTION],
            edited: true,
            facings: Vec::new(),
            parts: Vec::new(),
        });
        row.blocks[index] = number;
        row.facings.retain(|entry| usize::from(entry.cell) != index);
        row.parts.retain(|entry| usize::from(entry.cell) != index);
        loaded.changed = true;
        true
    }

    /// Stores every changed section, marked edited.
    pub(super) fn save(self) {
        for loaded in self.sections.into_inner().into_values().filter(|loaded| loaded.changed) {
            let Some(row) = loaded.row else { continue };
            if row.id == 0 {
                self.ctx.db.section().insert(row);
            } else {
                self.ctx.db.section().id().update(Section { edited: true, ..row });
            }
        }
    }

    fn read(&self, (chunk_x, chunk_z, level): SectionKey) -> Loaded {
        let row = self.ctx.db.section().by_position().filter((self.world_id, chunk_x, chunk_z, level)).next();
        Loaded { row, changed: false }
    }

    /// Inside the world and on generated land.
    fn writable(&self, [x, y, z]: [i64; 3]) -> bool {
        let half = i64::from(self.world_type.size / 2);
        let inside = (-half..half).contains(&x) && (-half..half).contains(&z) && (0..i64::from(self.world_type.height)).contains(&y);
        inside && self.is_generated([x, y, z])
    }

    fn is_generated(&self, at: [i64; 3]) -> bool {
        let ((chunk_x, chunk_z, _), _) = locate(at);
        *self.generated.borrow_mut().entry((chunk_x, chunk_z)).or_insert_with(|| {
            self.ctx.db.section().by_position().filter((self.world_id, chunk_x, chunk_z, 0u8)).next().is_some()
        })
    }

    /// Whether the cell holds a plant flowing fluid washes away (grass, a flower).
    pub(super) fn holds_plant(&self, at: [i64; 3]) -> bool {
        if self.cell(at) != Cell::Open {
            return false;
        }
        let (key, index) = locate(at);
        self.sections.borrow().get(&key).and_then(|loaded| loaded.row.as_ref()).is_some_and(|row| row.blocks[index] != 0)
    }

    /// The fluid at a cell and its state, when it holds one.
    pub(super) fn fluid_at(&self, at: [i64; 3]) -> Option<FluidCell> {
        match self.cell(at) {
            Cell::Fluid(cell) => Some(cell),
            _ => None,
        }
    }
}

impl Cells for Grid<'_> {
    fn cell(&self, at: [i64; 3]) -> Cell {
        if !self.writable(at) {
            return Cell::Closed;
        }
        let (key, index) = locate(at);
        let mut sections = self.sections.borrow_mut();
        let loaded = sections.entry(key).or_insert_with(|| self.read(key));
        // A generated section with no row holds only air.
        loaded.row.as_ref().map_or(Cell::Open, |row| self.palette.cell(row.blocks[index]))
    }
}
