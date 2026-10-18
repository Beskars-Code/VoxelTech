//! Exact streamed leaves and bounded real-column bootstrap; outside the finite world is air.

use content::Facing;
use worldgen::generate::{BlockRun, QueryWork, WorldPlan};

use super::super::cancel::Cancellation;
use super::reduction::Contributions;
use super::{BlockState, EditedSection, Footprint, Key, Provenance, Run, SIDE, Tile, edits};

pub(in crate::horizon) fn build(plan: &WorldPlan, key: Key, sections: &[EditedSection<'_>], half_size: i32, max_runs: usize, cancellation: &Cancellation) -> Option<Tile> {
    cancellation.check()?;
    let cancelled = || cancellation.check().is_none();
    let (bytes, visits) = super::super::work::query_limits(max_runs)?;
    let work = QueryWork::new(bytes, visits, &cancelled);
    // A leaf owns one selection and one allowance across all 225 streamed columns.
    let leaf = if key.level == 0 { Some(plan.try_chunk_columns(key.x, key.z, &work)?) } else { None };
    let mut columns = Vec::with_capacity(SIDE * SIDE);
    let mut remaining = max_runs;
    for line in 0..SIDE * SIDE {
        cancellation.check()?;
        if remaining < SIDE * SIDE - line { return None; }
        let footprint = key.footprint(line).clipped(half_size);
        let column = match footprint {
            None => vec![Run { bottom: 0, top: plan.height(), state: BlockState::AIR }],
            Some(footprint) => {
                let baseline = baseline(plan, leaf.as_ref(), line, footprint, max_runs, &work, cancellation)?;
                compose(&baseline, footprint, sections, plan.height(), max_runs, cancellation)?
            }
        };
        remaining = remaining.checked_sub(column.len())?;
        columns.push(column);
    }
    let provenance = leaf.as_ref().map_or(Provenance::SampledBootstrap, |_| Provenance::ExactLeaf);
    Some(Tile { key, columns, provenance })
}

fn baseline(plan: &WorldPlan, leaf: Option<&worldgen::generate::ChunkColumns<'_>>, line: usize, footprint: Footprint, max_runs: usize, work: &QueryWork<'_>, cancellation: &Cancellation) -> Option<Vec<Vec<Run>>> {
    match leaf {
        Some(query) => Some(vec![convert(query.try_column_runs(line, max_runs, work)?)]),
        None => probes(plan, footprint, max_runs, cancellation),
    }
}

fn probes(plan: &WorldPlan, footprint: Footprint, max_runs: usize, cancellation: &Cancellation) -> Option<Vec<Vec<Run>>> {
    let mut columns = Vec::with_capacity(4);
    let mut remaining = max_runs;
    for [east, south] in [[false, false], [true, false], [false, true], [true, true]] {
        cancellation.check()?;
        let x = if east { footprint.max[0] - 1 } else { footprint.min[0] };
        let z = if south { footprint.max[1] - 1 } else { footprint.min[1] };
        // Each point's feature/occupancy/composition scratch is dropped inside this call.
        // Returned runs belong to the separately capped baseline buffers before the next reset.
        let cancelled = || cancellation.check().is_none();
        let (bytes, visits) = super::super::work::query_limits(max_runs)?;
        let work = QueryWork::new(bytes, visits, &cancelled);
        let runs = plan.try_column_runs(x, z, remaining, &work)?;
        remaining = remaining.checked_sub(runs.len())?;
        columns.push(convert(runs));
    }
    Some(columns)
}

fn compose(baseline: &[Vec<Run>], footprint: Footprint, sections: &[EditedSection<'_>], height: i32, max_runs: usize, cancellation: &Cancellation) -> Option<Vec<Run>> {
    let mut contributions = Contributions::new(max_runs);
    for probe in baseline { contributions.add(probe.iter().copied(), footprint.area(), cancellation)?; }
    edits::apply(&mut contributions, baseline, footprint, sections, height, cancellation)?;
    contributions.finish(max_runs, cancellation)
}

fn convert(runs: Vec<BlockRun>) -> Vec<Run> {
    runs.into_iter().map(|run| Run {
        bottom: run.bottom,
        top: run.top,
        state: BlockState { number: run.number, part: run.part, facing: Facing::Up },
    }).collect()
}
