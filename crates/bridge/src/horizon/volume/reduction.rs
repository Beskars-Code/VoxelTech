//! Horizontal reduction sweeps interval endpoints; height is never quantized or expanded into empty voxels.

use std::collections::BTreeMap;

use super::super::cancel::Cancellation;
use super::{BlockState, Columns, Key, Provenance, Run, SIDE, Tile, append};

#[derive(Default)]
struct Change {
    added: u64,
    removed: u64,
}

const _: () = { assert!(size_of::<Change>() <= 16); };

#[derive(Clone, Copy)]
enum Sign { Add, Remove }

impl Sign {
    fn reversed(self) -> Self {
        match self { Self::Add => Self::Remove, Self::Remove => Self::Add }
    }
}

pub(super) struct Contributions {
    events: BTreeMap<i32, BTreeMap<BlockState, Change>>,
    entries: usize,
    limit: usize,
}

impl Contributions {
    pub fn new(max_runs: usize) -> Self {
        Self { events: BTreeMap::new(), entries: 0, limit: max_runs.saturating_mul(2) }
    }

    pub fn add(&mut self, runs: impl IntoIterator<Item = Run>, weight: u64, cancellation: &Cancellation) -> Option<()> {
        if weight == 0 { return Some(()); }
        for run in runs { cancellation.check()?; self.interval(run, weight, Sign::Add)?; }
        Some(())
    }

    pub fn subtract(&mut self, runs: &[Run], [bottom, top]: [i32; 2], weight: u64) -> Option<()> {
        for run in runs {
            let clipped = Run { bottom: run.bottom.max(bottom), top: run.top.min(top), state: run.state };
            if clipped.bottom < clipped.top { self.interval(clipped, weight, Sign::Remove)?; }
        }
        Some(())
    }

    fn interval(&mut self, run: Run, weight: u64, sign: Sign) -> Option<()> {
        self.endpoint(run.bottom, run.state, weight, sign)?;
        self.endpoint(run.top, run.state, weight, sign.reversed())
    }

    fn endpoint(&mut self, y: i32, state: BlockState, weight: u64, sign: Sign) -> Option<()> {
        let inserted = !self.events.get(&y).is_some_and(|states| states.contains_key(&state));
        if inserted && self.entries == self.limit { return None; }
        self.entries += usize::from(inserted);
        let change = self.events.entry(y).or_default().entry(state).or_default();
        match sign {
            Sign::Add => change.added += weight,
            Sign::Remove => change.removed += weight,
        }
        Some(())
    }

    pub fn finish(self, max_runs: usize, cancellation: &Cancellation) -> Option<Vec<Run>> {
        let mut runs = Vec::new();
        let mut weights = BTreeMap::new();
        let mut bottom = 0;
        for (top, changes) in self.events {
            cancellation.check()?;
            append_bounded(&mut runs, bottom, top, winner(&weights), max_runs)?;
            apply_changes(&mut weights, changes);
            bottom = top;
        }
        Some(runs)
    }
}

fn append_bounded(runs: &mut Vec<Run>, bottom: i32, top: i32, state: BlockState, limit: usize) -> Option<()> {
    if bottom >= top { return Some(()); }
    if runs.len() == limit && runs.last().is_none_or(|run| run.state != state) { return None; }
    append(runs, bottom, top, state);
    Some(())
}

fn apply_changes(weights: &mut BTreeMap<BlockState, u64>, changes: BTreeMap<BlockState, Change>) {
    for (state, change) in changes {
        let next = weights.get(&state).copied().unwrap_or(0) + change.added - change.removed;
        if next == 0 { weights.remove(&state); } else { weights.insert(state, next); }
    }
}

/// Any non-air state occupies the slab. The largest weight wins, with the smallest state on ties.
/// This preserves thin shapes by thickening them; recursive winners are not a global material histogram.
fn winner(weights: &BTreeMap<BlockState, u64>) -> BlockState {
    let mut best = BlockState::AIR;
    let mut weight = 0;
    for (&state, &count) in weights {
        if state.number != 0 && count > weight { best = state; weight = count; }
    }
    best
}

/// Children are x-fast: northwest, northeast, southwest, southeast, at one finer level.
pub(in crate::horizon) fn reduce(key: Key, children: [&impl Columns; 4], half_size: i32, height: i32, max_runs: usize, cancellation: &Cancellation) -> Option<Tile> {
    let mut columns = Vec::with_capacity(SIDE * SIDE);
    let mut remaining = max_runs;
    for line in 0..SIDE * SIDE {
        cancellation.check()?;
        let mut contributions = Contributions::new(remaining);
        for [dx, dz] in [[0, 0], [1, 0], [0, 1], [1, 1]] {
            let x = 2 * (line % SIDE) + dx;
            let z = 2 * (line / SIDE) + dz;
            let child = children[x / SIDE + 2 * (z / SIDE)];
            let fine = x % SIDE + SIDE * (z % SIDE);
            let area = child.key().footprint(fine).clipped(half_size).map_or(0, |footprint| footprint.area());
            contributions.add(child.column(fine), area, cancellation)?;
        }
        let mut column = contributions.finish(remaining, cancellation)?;
        if column.is_empty() { column.push(Run { bottom: 0, top: height, state: BlockState::AIR }); }
        remaining = remaining.checked_sub(column.len())?;
        columns.push(column);
    }
    let has_bootstrap = children.iter().any(|child| child.provenance().has_bootstrap());
    Some(Tile { key, columns, provenance: Provenance::ReducedChildren { has_bootstrap } })
}
