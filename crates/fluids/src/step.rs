//! One step of one fluid cell: it reacts with a fluid it touches, settles to what feeds it, then
//! flows on.

use content::{FLOWING_AMOUNTS, FluidState, VariantId};

use crate::cells::{Cell, Cells, FluidCell};
use crate::rules::{FluidKey, Rules};

const UP: [i64; 3] = [0, 1, 0];
const DOWN: [i64; 3] = [0, -1, 0];
const SIDES: [[i64; 3]; 4] = [[1, 0, 0], [-1, 0, 0], [0, 0, 1], [0, 0, -1]];

/// One cell a step changes.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Change {
    pub at: [i64; 3],
    pub becomes: Becomes,
}

/// What a changed cell holds now.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Becomes {
    /// Air: a flowing cell dried up.
    Empty,
    Fluid(FluidCell),
    /// A block a reaction made (lava meeting water turns to stone).
    Block(VariantId),
}

/// The changes the cell at `at` makes in one step, in order; none when it holds no fluid or is
/// settled. The caller writes them, then wakes each changed cell and the cells beside it.
pub fn step(rules: &Rules, cells: &impl Cells, at: [i64; 3]) -> Vec<Change> {
    let Cell::Fluid(here) = cells.cell(at) else { return Vec::new() };
    if let Some(block) = reaction(rules, cells, at, here) {
        return vec![Change { at, becomes: Becomes::Block(block.clone()) }];
    }
    let mut changes = Vec::new();
    let state = match here.state {
        FluidState::Source => FluidState::Source,
        _ => match settle(rules, cells, at, here.fluid) {
            Some(state) => state,
            None => return vec![Change { at, becomes: Becomes::Empty }],
        },
    };
    if state != here.state {
        changes.push(Change { at, becomes: Becomes::Fluid(FluidCell { fluid: here.fluid, state }) });
    }
    flow(rules, cells, at, FluidCell { fluid: here.fluid, state }, &mut changes);
    changes
}

/// What the cell turns into when it touches a fluid it reacts with, beside it or above it (lava under
/// water hardens; lava above water flows down into it instead, see `enter`).
fn reaction<'a>(rules: &'a Rules, cells: &impl Cells, at: [i64; 3], here: FluidCell) -> Option<&'a VariantId> {
    SIDES.iter().chain([&UP]).find_map(|&offset| match cells.cell(add(at, offset)) {
        Cell::Fluid(other) if other.fluid != here.fluid => rules.reaction(here.fluid, other.fluid, here.state == FluidState::Source),
        _ => None,
    })
}

/// What a flowing or falling cell holds once settled to what feeds it: falling under more of its
/// fluid, else one `drop` less than its fullest side; a source between two sources over ground when
/// the fluid renews; `None` once nothing feeds it.
fn settle(rules: &Rules, cells: &impl Cells, at: [i64; 3], fluid: FluidKey) -> Option<FluidState> {
    if cells.cell(add(at, UP)).state_of(fluid).is_some() {
        return Some(FluidState::Falling);
    }
    let sides: Vec<FluidState> = SIDES.iter().filter_map(|&offset| cells.cell(add(at, offset)).state_of(fluid)).collect();
    let sources = sides.iter().filter(|&&state| state == FluidState::Source).count();
    let below = cells.cell(add(at, DOWN));
    let held_up = below == Cell::Closed || below.state_of(fluid) == Some(FluidState::Source);
    if rules.fluid(fluid).renews && sources >= 2 && held_up {
        return Some(FluidState::Source);
    }
    let fullest = sides.iter().map(|state| state.amount()).max()?;
    fed(fullest, rules.fluid(fluid).drop)
}

/// Where the cell flows: down when it can, and sideways when it cannot (or when it is a source held
/// in by three others, as a pool's edge over a hole). Flowing fluid pouring into more of itself below
/// spreads no further on top.
fn flow(rules: &Rules, cells: &impl Cells, at: [i64; 3], here: FluidCell, changes: &mut Vec<Change>) {
    let below = add(at, DOWN);
    let falling = FluidCell { fluid: here.fluid, state: FluidState::Falling };
    if let Some(becomes) = enter(rules, cells.cell(below), falling) {
        changes.push(Change { at: below, becomes });
        if sources_beside(cells, at, here.fluid) >= 3 {
            spread(rules, cells, at, here, changes);
        }
        return;
    }
    if here.state == FluidState::Source || cells.cell(below).state_of(here.fluid).is_none() {
        spread(rules, cells, at, here, changes);
    }
}

/// How many sources of `fluid` lie beside the cell.
fn sources_beside(cells: &impl Cells, at: [i64; 3], fluid: FluidKey) -> usize {
    SIDES.iter().filter(|&&offset| cells.cell(add(at, offset)).state_of(fluid) == Some(FluidState::Source)).count()
}

/// Spreads the cell sideways, one `drop` less into each side it can fill.
fn spread(rules: &Rules, cells: &impl Cells, at: [i64; 3], here: FluidCell, changes: &mut Vec<Change>) {
    let Some(state) = fed(here.state.amount(), rules.fluid(here.fluid).drop) else { return };
    let spreading = FluidCell { fluid: here.fluid, state };
    for offset in SIDES {
        let side = add(at, offset);
        if let Some(becomes) = enter(rules, cells.cell(side), spreading) {
            changes.push(Change { at: side, becomes });
        }
    }
}

/// What a cell holding `target` becomes when `incoming` flows into it, or `None` when it stays as it
/// is: an open cell fills, a cell of the same fluid fills further unless it is a source or as full,
/// and a cell of a fluid `incoming` reacts with turns into that reaction's block.
fn enter(rules: &Rules, target: Cell, incoming: FluidCell) -> Option<Becomes> {
    match target {
        Cell::Open => Some(Becomes::Fluid(incoming)),
        Cell::Closed => None,
        Cell::Fluid(there) if there.fluid == incoming.fluid => fuller(incoming.state, there.state).then_some(Becomes::Fluid(incoming)),
        Cell::Fluid(there) => rules.reaction(incoming.fluid, there.fluid, false).map(|block| Becomes::Block(block.clone())),
    }
}

/// Whether `incoming` would fill a cell holding `there` further: never a source, and a falling cell
/// only by more falling.
fn fuller(incoming: FluidState, there: FluidState) -> bool {
    match (incoming, there) {
        (_, FluidState::Source) | (_, FluidState::Falling) => false,
        (FluidState::Falling, FluidState::Flowing(_)) => true,
        (incoming, there) => incoming.amount() > there.amount(),
    }
}

/// A flowing state fed by a neighbor holding `amount`, one `drop` less; `None` when nothing is left.
fn fed(amount: u8, drop: u8) -> Option<FluidState> {
    let left = amount.checked_sub(drop).filter(|&left| left > 0)?;
    Some(FluidState::Flowing(left.min(FLOWING_AMOUNTS)))
}

fn add(at: [i64; 3], offset: [i64; 3]) -> [i64; 3] {
    [at[0] + offset[0], at[1] + offset[1], at[2] + offset[2]]
}
