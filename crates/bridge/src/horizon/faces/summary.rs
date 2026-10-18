//! Bounded selection metadata only. Local relief is measured, never an unsampled-world error bound.

use mesher::{CoarseClass, Mesher};

use super::{Mesh, profile};
use super::super::cancel::Cancellation;
use super::super::volume::{BlockState, Columns, Run, SIDE};

type ExposedLiquid = Option<(BlockState, i32)>;

pub(super) fn apply(mesh: &mut Mesh, source: &impl Columns, mesher: &Mesher, cancellation: &Cancellation) -> Option<()> {
    let (columns, liquid) = columns(source, mesher, cancellation)?;
    mesh.error = relief(&columns);
    mesh.flags = flags(&liquid);
    if mesh.bounds[0] > mesh.bounds[1] { mesh.bounds = [0.0, 0.0]; }
    Some(())
}

fn columns(source: &impl Columns, mesher: &Mesher, cancellation: &Cancellation) -> Option<([f32; SIDE * SIDE], [ExposedLiquid; SIDE * SIDE])> {
    let mut columns = [0.0_f32; SIDE * SIDE];
    let mut liquid = [None; SIDE * SIDE];
    for line in 0..SIDE * SIDE {
        let Some(run) = top(source.column(line), mesher, cancellation)? else { continue; };
        columns[line] = run.top as f32;
        liquid[line] = profile(mesher, run.state, 3).filter(|face| face.class == CoarseClass::Liquid).map(|_| (run.state, run.top));
    }
    Some((columns, liquid))
}

fn top(runs: impl Iterator<Item = Run>, mesher: &Mesher, cancellation: &Cancellation) -> Option<Option<Run>> {
    let mut top = None;
    for run in runs {
        cancellation.check()?;
        if (0..6).any(|face| profile(mesher, run.state, face).is_some()) { top = Some(run); }
    }
    Some(top)
}

fn flags(liquid: &[ExposedLiquid; SIDE * SIDE]) -> u32 {
    let wet = liquid.iter().filter(|column| column.is_some()).count();
    let shore = u32::from(wet > 0 && wet < SIDE * SIDE);
    let uniform = liquid[0].is_some() && liquid.iter().all(|column| *column == liquid[0]);
    shore | (u32::from(uniform) << 2)
}

fn relief(columns: &[f32; SIDE * SIDE]) -> f32 {
    let mut error = 0.0_f32;
    for line in 0..SIDE * SIDE {
        if line % SIDE + 1 < SIDE { error = error.max((columns[line] - columns[line + 1]).abs()); }
        if line / SIDE + 1 < SIDE { error = error.max((columns[line] - columns[line + SIDE]).abs()); }
    }
    error
}
