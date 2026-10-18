//! Greedy masks for horizontal faces and sparse endpoint sweeps for vertical faces.

use std::collections::BTreeMap;

use super::{FaceKey, Mesh, Rect};
use super::super::cancel::Cancellation;
use super::super::volume::SIDE;

#[derive(Default)]
struct Edge { add: u16, remove: u16 }

const _: () = { assert!(size_of::<Edge>() <= 8); };

pub(super) struct Groups {
    horizontal: BTreeMap<FaceKey, [u16; SIDE]>,
    sides: BTreeMap<FaceKey, BTreeMap<u16, Edge>>,
    groups: usize,
    events: usize,
    limit: usize,
}

impl Groups {
    pub fn new(limit: usize) -> Self {
        Self { horizontal: BTreeMap::new(), sides: BTreeMap::new(), groups: 0, events: 0, limit }
    }

    fn group(&mut self) -> Option<()> {
        if self.groups == self.limit { return None; }
        self.groups += 1;
        Some(())
    }

    pub fn horizontal(&mut self, key: FaceKey, x: usize, z: usize) -> Option<()> {
        if !self.horizontal.contains_key(&key) { self.group()?; }
        self.horizontal.entry(key).or_default()[z] |= 1 << x;
        Some(())
    }

    pub fn side(&mut self, key: FaceKey, u: usize, bottom: u16, top: u16) -> Option<()> {
        if !self.sides.contains_key(&key) { self.group()?; }
        let edges = self.sides.entry(key).or_default();
        edge(edges, bottom, &mut self.events, self.limit)?.add |= 1 << u;
        edge(edges, top, &mut self.events, self.limit)?.remove |= 1 << u;
        Some(())
    }

    pub fn emit(self, mesh: &mut Mesh, cancellation: &Cancellation) -> Option<()> {
        for (key, mut rows) in self.horizontal {
            cancellation.check()?;
            horizontal(mesh, key, &mut rows, cancellation)?;
        }
        for (key, edges) in self.sides {
            cancellation.check()?;
            sides(mesh, key, edges, cancellation)?;
        }
        Some(())
    }
}

fn edge<'a>(edges: &'a mut BTreeMap<u16, Edge>, y: u16, count: &mut usize, limit: usize) -> Option<&'a mut Edge> {
    if edges.contains_key(&y) { return edges.get_mut(&y); }
    if *count == limit.saturating_mul(2) { return None; }
    *count += 1;
    Some(edges.entry(y).or_default())
}

fn span(bits: u16) -> (usize, usize, u16) {
    let start = bits.trailing_zeros() as usize;
    let width = (bits >> start).trailing_ones() as usize;
    (start, width, ((1u16 << width) - 1) << start)
}

fn horizontal(mesh: &mut Mesh, key: FaceKey, rows: &mut [u16; SIDE], cancellation: &Cancellation) -> Option<()> {
    for z in 0..SIDE {
        while rows[z] != 0 {
            cancellation.check()?;
            let (x, width, mask) = span(rows[z]);
            let height = (z..SIDE).take_while(|&row| rows[row] & mask == mask).count();
            for row in &mut rows[z..z + height] { *row &= !mask; }
            mesh.push(Rect { key, u: x as u16, v: z as u16, width: width as u16, height: height as u16 })?;
        }
    }
    Some(())
}

fn sides(mesh: &mut Mesh, key: FaceKey, edges: BTreeMap<u16, Edge>, cancellation: &Cancellation) -> Option<()> {
    let mut active = 0;
    let mut bottom = 0;
    let mut pending: BTreeMap<(u16, u16), Rect> = BTreeMap::new();
    for (top, edge) in edges {
        cancellation.check()?;
        extend(mesh, key, &mut pending, active, bottom, top)?;
        active = (active & !edge.remove) | edge.add;
        bottom = top;
    }
    for rect in pending.into_values() { mesh.push(rect)?; }
    Some(())
}

fn extend(mesh: &mut Mesh, key: FaceKey, pending: &mut BTreeMap<(u16, u16), Rect>, mut bits: u16, bottom: u16, top: u16) -> Option<()> {
    let mut next = BTreeMap::new();
    while bits != 0 {
        let (start, width, mask) = span(bits);
        let segment = (start as u16, width as u16);
        let mut rect = pending.remove(&segment).unwrap_or(Rect { key, u: segment.0, v: bottom, width: segment.1, height: 0 });
        rect.height += top - bottom;
        next.insert(segment, rect);
        bits &= !mask;
    }
    for rect in std::mem::replace(pending, next).into_values() { mesh.push(rect)?; }
    Some(())
}
