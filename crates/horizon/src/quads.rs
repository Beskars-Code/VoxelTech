//! Faces between solid cells and open air, and the faces of liquid under open air, merged into
//! rectangles inside each node and packed into quads. A side face also shows toward a liquid whose surface lies lower.

use crate::blocks::{Block, BlockKey, BlockTable, Solidity};
use crate::cells::{Cells, LAYER, SIDE};
use crate::light::Light;
use crate::TILE_CELLS;

/// Quad groups: the solid faces of each direction (+X, -X, +Y, -Y, +Z, -Z), then all liquid faces.
pub const BUCKETS: usize = 7;
pub const WATER_BUCKET: usize = 6;

const CELLS: usize = TILE_CELLS as usize;
const PRESENT: u32 = 1 << 31;
const FLUID_CORNERS: u32 = 1 << 5;

/// One merged rectangle in 8 bytes. `low`: the corner cell inside its node (x, y, z: 5 bits each, from bit 0),
/// width - 1 and height - 1 along the face's u and v axes (5 bits each, from bit 15), the direction (3 bits, from
/// bit 25, the mesher's order) and the sky light in front of it (4 bits, from bit 28). `high`: the atlas tile (16
/// bits), then bit 16 when the tile's alpha holds glow, then from bit 17 (10 bits) a liquid's inset: how many blocks
/// below the top of its cells its surface lies, so the face's top edge comes down that far. The face's u axis is the
/// next axis after its own (x, y, z wrapping), v the one after that.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Quad {
    pub low: u32,
    pub high: u32,
}

/// Canonical unit-face neighbors in +u, -u, +v, -v order. Flags hold blend bits,
/// rotation in bit 4 and fluid corners in bit 5. `reserved` packs those four
/// heights as 7-bit values in 1/96 block units, indexed by x then z.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Surface {
    pub tiles: [u16; 4],
    pub flags: u32,
    pub reserved: u32,
}

#[derive(Clone, Copy, Default, PartialEq, Eq)]
struct FaceKey {
    packed: u32,
    surface: Surface,
}

impl FaceKey {
    const EMPTY: Self = Self { packed: 0, surface: Surface { tiles: [0; 4], flags: 0, reserved: 0 } };
}

/// One node's quads.
pub struct NodeMesh {
    /// Which node of the tile, counting up from the bottom of the world.
    pub node: i32,
    /// Quads by bucket: `counts[0]` of bucket 0 first, and so on.
    pub quads: Vec<Quad>,
    pub counts: [u32; BUCKETS],
    /// The lowest and highest heights its quads reach, in blocks.
    pub heights: [i32; 2],
    /// Finest nodes retain real per-block neighbor materials; coarse nodes need no auxiliary allocation.
    pub surfaces: Vec<Surface>,
}

pub(crate) fn mesh(cells: &Cells, light: &Light, table: &BlockTable, cancelled: &dyn Fn() -> bool) -> Option<Vec<NodeMesh>> {
    let mut nodes = Vec::new();
    for node in 0..cells.rows.div_ceil(CELLS) {
        if cancelled() {
            return None;
        }
        if let Some(mesh) = mesh_node(cells, light, table, node) {
            nodes.push(mesh);
        }
    }
    Some(nodes)
}

fn mesh_node(cells: &Cells, light: &Light, table: &BlockTable, node: usize) -> Option<NodeMesh> {
    let first_row = node * CELLS;
    let rows = (cells.rows - first_row).min(CELLS);
    if !has_surface(cells, light, first_row, rows) {
        return None;
    }
    let scan = Scan { cells, light, table, first_row, extent: [CELLS, rows, CELLS] };
    let mut quads = NodeQuads::new(cells.key.level == 0);
    for direction in 0..6 {
        scan.merge_direction(Direction::new(direction), &mut quads);
    }
    quads.into_mesh(node, first_row, cells.key.cell() as i32)
}

/// One of the six directions faces look (+X, -X, +Y, -Y, +Z, -Z, the mesher's order) and the axes of its rectangles:
/// `u` is the next axis after the face's own (x, y, z wrapping), `v` the one after that.
#[derive(Clone, Copy)]
struct Direction {
    index: usize,
    axis: usize,
    u_axis: usize,
    v_axis: usize,
}

impl Direction {
    fn new(index: usize) -> Self {
        let axis = index / 2;
        Self { index, axis, u_axis: (axis + 1) % 3, v_axis: (axis + 2) % 3 }
    }

    fn positive(self) -> bool {
        self.index.is_multiple_of(2)
    }

    /// How far a padded index moves to the cell in front of a face.
    fn step(self) -> isize {
        let stride = [1isize, LAYER as isize, SIDE as isize][self.axis];
        if self.positive() { stride } else { -stride }
    }

    /// The layer facing out of the tile on this side; its surface cells get skirts. None along y.
    fn border(self) -> Option<usize> {
        (self.axis != 1).then_some(if self.positive() { CELLS - 1 } else { 0 })
    }

    /// The cell `[x, y, z]` at `layer` along the face's own axis and at `(u, v)` across it.
    fn cell(self, layer: usize, u: usize, v: usize) -> [usize; 3] {
        let mut at = [0; 3];
        at[self.axis] = layer;
        at[self.u_axis] = u;
        at[self.v_axis] = v;
        at
    }

    /// How many cells tall (along y) a rectangle `width` along u and `height` along v is.
    fn tall(self, width: usize, height: usize) -> usize {
        [1, width, height][[self.axis, self.u_axis, self.v_axis].iter().position(|&a| a == 1).expect("one axis is y")]
    }
}

/// A node's quads as they are found: by bucket, with the lowest and highest cell rows they reach.
struct NodeQuads {
    buckets: [Vec<Quad>; BUCKETS],
    surfaces: [Vec<Surface>; BUCKETS],
    canonical: bool,
    span: [i32; 2],
}

impl NodeQuads {
    fn new(canonical: bool) -> Self {
        Self { buckets: Default::default(), surfaces: Default::default(), canonical, span: [i32::MAX, i32::MIN] }
    }

    /// Adds a quad to `bucket`; it starts at cell `at` and is `tall` cells high.
    fn push(&mut self, bucket: usize, at: [usize; 3], tall: usize, quad: Quad, surface: Surface) {
        self.span = [self.span[0].min(at[1] as i32), self.span[1].max((at[1] + tall) as i32)];
        self.buckets[bucket].push(quad);
        if self.canonical { self.surfaces[bucket].push(surface); }
    }

    /// The node's mesh, or `None` when it holds no quad. `cell` is the blocks along one cell.
    fn into_mesh(self, node: usize, first_row: usize, cell: i32) -> Option<NodeMesh> {
        let counts = self.buckets.each_ref().map(|bucket| bucket.len() as u32);
        if counts.iter().all(|&count| count == 0) {
            return None;
        }
        let base = (first_row as i32) * cell;
        Some(NodeMesh { node: node as i32, quads: self.buckets.concat(), surfaces: self.surfaces.concat(), counts, heights: [base + self.span[0] * cell, base + self.span[1] * cell] })
    }
}

/// The merge keys of one layer of faces, by `v * CELLS + u`.
type Keys = [FaceKey; CELLS * CELLS];

/// The node being meshed: the tile's cells, light and blocks, and the cell rows the node covers.
struct Scan<'a> {
    cells: &'a Cells,
    light: &'a Light,
    table: &'a BlockTable,
    first_row: usize,
    /// Cells along x, y (the node's rows) and z.
    extent: [usize; 3],
}

impl Scan<'_> {
    /// Merges the faces looking `direction`, layer by layer, into rectangles added to `quads`.
    fn merge_direction(&self, direction: Direction, quads: &mut NodeQuads) {
        let mut solid: Keys = [FaceKey::EMPTY; CELLS * CELLS];
        let mut water: Keys = [FaceKey::EMPTY; CELLS * CELLS];
        let (across, down) = (self.extent[direction.u_axis], self.extent[direction.v_axis]);
        for layer in 0..self.extent[direction.axis] {
            self.fill_keys(direction, layer, &mut solid, &mut water);
            let mut emit = |bucket: usize, u: usize, v: usize, width: usize, height: usize, key: FaceKey| {
                let at = direction.cell(layer, u, v);
                quads.push(bucket, at, direction.tall(width, height), pack(at, width, height, direction.index, key), key.surface);
            };
            merge(&mut solid, across, down, |u, v, w, h, key| emit(direction.index, u, v, w, h, key));
            merge(&mut water, across, down, |u, v, w, h, key| emit(WATER_BUCKET, u, v, w, h, key));
        }
    }

    /// Fills `solid` and `water` with the merge keys of the faces looking `direction` from the cells of `layer`.
    fn fill_keys(&self, direction: Direction, layer: usize, solid: &mut Keys, water: &mut Keys) {
        let (step, border) = (direction.step(), direction.border());
        for v in 0..self.extent[direction.v_axis] {
            for u in 0..self.extent[direction.u_axis] {
                let at = direction.cell(layer, u, v);
                let index = ((self.first_row + at[1] + 1) * SIDE + at[2] + 1) * SIDE + at[0] + 1;
                let front = (index as isize + step) as usize;
                let (solid_key, water_key) = match face(self.cells, self.light, self.table, index, front, direction.index) {
                    (FaceKey { packed: 0, .. }, FaceKey { packed: 0, .. }) if border == Some(layer) => boundary_face(self.cells, self.table, index, direction.index),
                    keys => keys,
                };
                solid[v * CELLS + u] = self.with_fluid(self.with_neighbors(solid_key, index, direction), index);
                water[v * CELLS + u] = self.with_fluid(water_key, index);
            }
        }
    }

    fn with_neighbors(&self, mut key: FaceKey, index: usize, direction: Direction) -> FaceKey {
        if self.cells.key.level != 0 || key.packed == 0 || !self.table.get(self.cells.blocks[index]).opaque { return key; }
        let strides = [1isize, LAYER as isize, SIDE as isize];
        let u = strides[direction.u_axis];
        let v = strides[direction.v_axis];
        for (side, offset) in [u, -u, v, -v].into_iter().enumerate() {
            let beside = (index as isize + offset) as usize;
            if self.blend_neighbor(index, beside, direction) {
                key.surface.tiles[side] = self.table.get(self.cells.blocks[beside]).tiles[direction.index];
                key.surface.flags |= 1 << side;
            }
        }
        key
    }

    fn with_fluid(&self, mut key: FaceKey, index: usize) -> FaceKey {
        if self.cells.key.level != 0 || key.packed == 0 || self.table.get(self.cells.blocks[index]).fluid.is_none() { return key; }
        key.surface.flags |= FLUID_CORNERS;
        key.surface.reserved = crate::fluid::corner_bits(self.cells, self.table, index);
        key.packed &= !(1023 << 21);
        key
    }

    fn blend_neighbor(&self, index: usize, beside: usize, direction: Direction) -> bool {
        let front = (beside as isize + direction.step()) as usize;
        self.table.get(self.cells.blocks[beside]).opaque
            && !self.table.get(self.cells.blocks[front]).opaque
            && self.table.blends(self.cells.blocks[index], self.cells.blocks[beside])
    }
}

/// Whether a node holds any face: some cell in it or just beside it is open, and some is solid or liquid.
fn has_surface(cells: &Cells, light: &Light, first_row: usize, rows: usize) -> bool {
    let range = first_row * LAYER..(first_row + rows + 2) * LAYER;
    let open = cells.key.level == 0 || light.open[range.clone()].iter().any(|&open| open);
    open && cells.solidity[range].iter().any(|&solidity| solidity != Solidity::Empty)
}

/// The merge keys of the solid face and the liquid face of `index` toward `front`: 0 for none, else the face's
/// tile, the sky light in front of it and whether it glows. A face shows toward open air, and sideways toward an
/// open liquid whose surface lies lower than this cell's top, which would leave a slit onto the sky above it.
fn face(cells: &Cells, light: &Light, table: &BlockTable, index: usize, front: usize, direction: usize) -> (FaceKey, FaceKey) {
    if !shows_face(cells, light, table, index, front, direction) {
        return (FaceKey::EMPTY, FaceKey::EMPTY);
    }
    face_key(table, cells.blocks[index], cells.insets[index], light.level[front], direction)
}

fn shows_face(cells: &Cells, light: &Light, table: &BlockTable, index: usize, front: usize, direction: usize) -> bool {
    if cells.key.level == 0 { return canonical_shows(cells, table, index, front, direction); }
    light.open[front] && coarse_shows(cells, index, front, direction)
}

fn canonical_shows(cells: &Cells, table: &BlockTable, index: usize, front: usize, direction: usize) -> bool {
    let own = table.get(cells.blocks[index]);
    let beyond = table.get(cells.blocks[front]);
    if let Some(fluid) = own.fluid {
        return !beyond.opaque && beyond.fluid.is_none_or(|other| other.family != fluid.family);
    }
    if own.opaque { return !beyond.opaque; }
    coarse_shows(cells, index, front, direction)
}

fn coarse_shows(cells: &Cells, index: usize, front: usize, direction: usize) -> bool {
    match cells.solidity[front] {
        Solidity::Empty => true,
        Solidity::Liquid => direction / 2 != 1 && cells.insets[front] > cells.insets[index],
        Solidity::Solid => false,
    }
}

/// The merge key of a block's face in `direction` lit by `sky`, as a solid face or a liquid one: its tile (16 bits),
/// sky light (4), glow (1), and a liquid's inset (10).
fn face_key(table: &BlockTable, number: BlockKey, inset: u16, sky: u8, direction: usize) -> (FaceKey, FaceKey) {
    let block = table.get(number);
    let packed = PRESENT | u32::from(inset) << 21 | u32::from(block.glows) << 20 | u32::from(sky) << 16 | u32::from(block.tiles[direction]);
    let rotation = u32::from(block.random_rotation && direction / 2 == 1) << 4;
    let key = FaceKey { packed, surface: Surface { tiles: [block.tiles[direction]; 4], flags: rotation, reserved: 0 } };
    route_key(block, key)
}

fn route_key(block: Block, key: FaceKey) -> (FaceKey, FaceKey) {
    if block.solidity == Solidity::Empty { return (FaceKey::EMPTY, FaceKey::EMPTY); }
    if block.fluid.is_some_and(|fluid| fluid.see_through) { return (FaceKey::EMPTY, key); }
    (key, FaceKey::EMPTY)
}

/// Closes the tile's voxel volume at its horizontal boundary. The adjacent tile can have another resolution and
/// different occupancy from this tile's padding, so its predicted solid cells cannot hide these transition faces.
fn boundary_face(cells: &Cells, table: &BlockTable, index: usize, direction: usize) -> (FaceKey, FaceKey) {
    // These faces can be exposed precisely because the sampled neighbor disagrees. Its solid padding is not
    // evidence of darkness outside this tile; use exterior daylight for that unresolved boundary.
    face_key(table, cells.blocks[index], cells.insets[index], 15, direction)
}

/// Greedy rectangles over a `width` by `height` grid of keys (row stride 30): each takes the longest run of equal
/// keys along u, then grows along v while the whole run matches. Clears what it takes.
fn merge(keys: &mut Keys, width: usize, height: usize, mut emit: impl FnMut(usize, usize, usize, usize, FaceKey)) {
    for v in 0..height {
        let mut u = 0;
        while u < width {
            let key = keys[v * CELLS + u];
            if key.packed == 0 {
                u += 1;
                continue;
            }
            let (across, up) = merge_extent(keys, [width, height], (u, v), key);
            for row in v..v + up {
                keys[row * CELLS + u..row * CELLS + u + across].fill(FaceKey::EMPTY);
            }
            emit(u, v, across, up, key);
            u += across;
        }
    }
}

fn merge_extent(keys: &Keys, [width, height]: [usize; 2], at: (usize, usize), key: FaceKey) -> (usize, usize) {
    // A liquid face whose corners stand at different heights slopes and stays one cell; a level one (a still sea or lake)
    // merges like any face, as every corner of the rectangle then comes down the same: unmerged, the finest tiles held
    // millions of one-block sea quads.
    if key.surface.flags & FLUID_CORNERS != 0 && !level_corners(key.surface.reserved) { return (1, 1); }
    let across = run_along_u(keys, width, at, key);
    (across, run_along_v(keys, height, at, across, key))
}

/// Whether a liquid face's four corner heights (`Surface::reserved`, 7 bits each) are all the same.
fn level_corners(corners: u32) -> bool {
    let first = corners & 0x7F;
    (1..4).all(|corner| (corners >> (corner * 7)) & 0x7F == first)
}

/// How many keys equal to `key` run along u from `(u, v)`, within `width`.
fn run_along_u(keys: &Keys, width: usize, (u, v): (usize, usize), key: FaceKey) -> usize {
    let mut across = 1;
    while u + across < width && keys[v * CELLS + u + across] == key {
        across += 1;
    }
    across
}

/// How many rows from `v` on, within `height`, hold `across` keys equal to `key` from `u`.
fn run_along_v(keys: &Keys, height: usize, (u, v): (usize, usize), across: usize, key: FaceKey) -> usize {
    let mut up = 1;
    while v + up < height && keys[(v + up) * CELLS + u..(v + up) * CELLS + u + across].iter().all(|&other| other == key) {
        up += 1;
    }
    up
}

fn pack(at: [usize; 3], width: usize, height: usize, direction: usize, face: FaceKey) -> Quad {
    let key = face.packed;
    let light = (key >> 16) & 15;
    let low = at[0] as u32
        | (at[1] as u32) << 5
        | (at[2] as u32) << 10
        | (width as u32 - 1) << 15
        | (height as u32 - 1) << 20
        | (direction as u32) << 25
        | light << 28;
    Quad { low, high: key & 0xFFFF | (key >> 20 & 1) << 16 | (key >> 21 & 1023) << 17 | (face.surface.flags >> 4 & 1) << 27 }
}
