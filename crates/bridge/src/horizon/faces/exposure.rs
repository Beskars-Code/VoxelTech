//! Sweep adjacent interval endpoints, emitting only exposed slabs and run boundaries.
//! Sky is local column exposure, not propagated sky or block lighting; open sides stay readable.

use mesher::Mesher;

use super::{FaceKey, Style, profile, visible};
use super::merge::Groups;
use super::super::cancel::Cancellation;
use super::super::volume::{BlockState, Columns, Run, SIDE};

pub(super) fn column(groups: &mut Groups, source: &impl Columns, mesher: &Mesher, line: usize, height: i32, cancellation: &Cancellation) -> Option<()> {
    let occluder = occluder(source.column(line), mesher, cancellation)?;
    horizontal(groups, source, mesher, line, occluder, cancellation)?;
    for face in [0, 1, 4, 5] { side(groups, source, mesher, line, face, [height, occluder], cancellation)?; }
    Some(())
}

fn occluder(runs: impl Iterator<Item = Run>, mesher: &Mesher, cancellation: &Cancellation) -> Option<i32> {
    let mut top = 0;
    for run in runs {
        cancellation.check()?;
        if profile(mesher, run.state, 3).is_some_and(|face| face.occludes) { top = run.top; }
    }
    Some(top)
}

fn horizontal(groups: &mut Groups, source: &impl Columns, mesher: &Mesher, line: usize, occluder: i32, cancellation: &Cancellation) -> Option<()> {
    let mut runs = source.column(line).peekable();
    let mut previous = BlockState::AIR;
    while let Some(run) = runs.next() {
        cancellation.check()?;
        let above = runs.peek().map_or(BlockState::AIR, |run| run.state);
        add_horizontal(groups, mesher, line, run, (2, run.bottom, previous), occluder)?;
        add_horizontal(groups, mesher, line, run, (3, run.top, above), occluder)?;
        previous = run.state;
    }
    Some(())
}

fn add_horizontal(groups: &mut Groups, mesher: &Mesher, line: usize, run: Run, (face, y, other): (u8, i32, BlockState), occluder: i32) -> Option<()> {
    let Some(own) = profile(mesher, run.state, face) else { return Some(()); };
    if !visible(mesher, own, other, face) { return Some(()); }
    let sky = if face == 2 { 160 } else if y < occluder { 208 } else { 255 };
    let key = FaceKey { face, plane: y as u16, style: Style::new(run.state, own, sky) };
    groups.horizontal(key, line % SIDE, line / SIDE)
}

fn neighbor(line: usize, face: u8) -> Option<usize> {
    let x = line % SIDE;
    let z = line / SIDE;
    match face {
        0 => (x > 0).then(|| line - 1),
        1 => (x + 1 < SIDE).then_some(line + 1),
        4 => (z > 0).then(|| line - SIDE),
        _ => (z + 1 < SIDE).then_some(line + SIDE),
    }
}

fn side(groups: &mut Groups, source: &impl Columns, mesher: &Mesher, line: usize, face: u8, [height, occluder]: [i32; 2], cancellation: &Cancellation) -> Option<()> {
    let mut adjacent = neighbor(line, face).map(|line| source.column(line).peekable());
    for run in source.column(line) {
        let mut bottom = run.bottom;
        while bottom < run.top {
            cancellation.check()?;
            let other = adjacent.as_mut().and_then(|runs| runs.peek().copied()).unwrap_or(Run { bottom: 0, top: height, state: BlockState::AIR });
            let top = run.top.min(other.top);
            add_side(groups, mesher, line, face, Run { bottom, top, state: run.state }, other.state, occluder)?;
            if let Some(runs) = adjacent.as_mut().filter(|_| top == other.top) { runs.next(); }
            bottom = top;
        }
    }
    Some(())
}

fn add_side(groups: &mut Groups, mesher: &Mesher, line: usize, face: u8, run: Run, other: BlockState, occluder: i32) -> Option<()> {
    let Some(own) = profile(mesher, run.state, face) else { return Some(()); };
    if !visible(mesher, own, other, face) { return Some(()); }
    let (plane, u) = if face < 2 { (line % SIDE + usize::from(face == 1), line / SIDE) } else { (line / SIDE + usize::from(face == 5), line % SIDE) };
    let sky = if run.top < occluder { 192 } else { 240 };
    groups.side(FaceKey { face, plane: plane as u16, style: Style::new(run.state, own, sky) }, u, run.bottom as u16, run.top as u16)
}
