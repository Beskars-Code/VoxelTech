//! Which tiles a camera wants, Voxy's rule: a tile splits into its four children while its cells
//! would look bigger than the allowed pixel error from the camera. The answer depends only on
//! where the camera is, never on where it looks, so turning around unloads nothing. Tiles the
//! planet's curve sinks below the horizon are not wanted at all.

use crate::{MAX_LEVEL, Planet, TILE_CELLS, TileKey};

/// What a camera sees from where it stands. Positions and distances are in blocks.
pub struct View {
    /// The camera: x east, y up, z south.
    pub camera: [f64; 3],
    /// How far the far terrain reaches, the game's fog barrier; 0 for the whole world.
    pub range: f64,
    /// Pixels one block covers one block away: half the viewport's width over the tangent of half the field of view.
    pub scale: f64,
    /// The largest a cell may look before its tile splits, in pixels.
    pub pixel_error: f64,
    pub planet: Planet,
}

impl View {
    /// How far far terrain reaches: the range, from any height (the game's fog hides everything there, so climbing
    /// adds nothing to build or draw), never past the world's width. 0 reaches the whole world.
    pub fn reach(&self, half_size: i64) -> f64 {
        if self.range <= 0.0 {
            return 0.0;
        }
        self.range.min(half_size as f64 * 2.0)
    }
}

/// One wanted tile, and whether the view wants its children instead.
#[derive(Clone, Copy, Debug)]
pub struct Wanted {
    pub key: TileKey,
    pub split: bool,
}

/// Conservative render bounds and an independently measured local reconstruction error estimate.
#[derive(Clone, Copy, Debug)]
pub struct TileMetadata {
    pub heights: [i32; 2],
    pub detail_error: i32,
}

/// The wanted tiles, parents before their children. `heights(key)` gives a built tile's lowest and highest block,
/// so its distance counts from its real terrain; an unbuilt tile uses its parent's, or the whole world's height,
/// and waits to be built before it splits, so tiles come coarse first and each split knows the real terrain.
pub fn select(view: &View, half_size: i64, height: i32, heights: &dyn Fn(TileKey) -> Option<[i32; 2]>) -> Vec<Wanted> {
    select_with_metadata(view, half_size, height, &|key| heights(key).map(|heights| TileMetadata { heights, detail_error: 0 }))
}

/// Selects using observed local error as well as the baseline projected cell size.
pub fn select_with_metadata(view: &View, half_size: i64, height: i32, metadata: &dyn Fn(TileKey) -> Option<TileMetadata>) -> Vec<Wanted> {
    let world = half_size as f64 * 2.0;
    let reach = if view.range > 0.0 { view.reach(half_size) } else { world };
    let level = root_level(reach);
    let mut wanted = Vec::new();
    for key in roots(view.camera, reach, level, half_size) {
        visit(view, reach, key, [0, height], half_size, metadata, &mut wanted);
    }
    wanted
}

/// The coarsest level used for a range: the first whose tiles are at least a quarter of it across.
fn root_level(range: f64) -> u8 {
    (0..MAX_LEVEL).find(|&level| (i64::from(TILE_CELLS) << level) as f64 * 4.0 >= range).unwrap_or(MAX_LEVEL)
}

fn roots(camera: [f64; 3], range: f64, level: u8, half_size: i64) -> Vec<TileKey> {
    let side = (i64::from(TILE_CELLS) << level) as f64;
    let span = |center: f64| ((center - range) / side).floor() as i32..=((center + range) / side).floor() as i32;
    let mut keys = Vec::new();
    for z in span(camera[2]) {
        for x in span(camera[0]) {
            let key = TileKey { level, x, z };
            let (west, north) = key.origin();
            let near = [nearest(camera[0], west as f64, side), nearest(camera[2], north as f64, side)];
            if touches_world(key, half_size) && (near[0] - camera[0]).hypot(near[1] - camera[2]) <= range {
                keys.push(key);
            }
        }
    }
    keys
}

fn visit(
    view: &View,
    reach: f64,
    key: TileKey,
    inherited: [i32; 2],
    half_size: i64,
    metadata: &dyn Fn(TileKey) -> Option<TileMetadata>,
    wanted: &mut Vec<Wanted>,
) {
    let built = metadata(key);
    let span = built.map_or(inherited, |tile| tile.heights);
    // Past the reach the fog hides everything, and a hidden tile's children stand no higher and no nearer, so neither
    // a tile wholly past it nor one sunk below the horizon is wanted, children included.
    let distance = ground_distance(view, key);
    let margin = 2.0 * view.pixel_error / view.scale;
    if distance > reach || view.planet.hides(view.camera[1], distance, f64::from(span[1]), margin) {
        return;
    }
    let split = built.is_some_and(|tile| splits(view, key, tile));
    wanted.push(Wanted { key, split });
    if !split {
        return;
    }
    for child in children(key) {
        if touches_world(child, half_size) {
            visit(view, reach, child, span, half_size, metadata, wanted);
        }
    }
}

/// Whether any of the tile lies inside the world, which reaches `half_size` blocks from the center each way.
fn touches_world(key: TileKey, half_size: i64) -> bool {
    let (west, north) = key.origin();
    west < half_size && north < half_size && west + key.side() > -half_size && north + key.side() > -half_size
}

/// Whether a tile gives way to its four children: it is built, not the finest level, and its cells look bigger than
/// the allowed pixel error. `span` is its lowest and highest block.
fn splits(view: &View, key: TileKey, metadata: TileMetadata) -> bool {
    key.level > 0 && needs_detail(view, key, metadata)
}

/// How much finer than its cell size alone a tile's ground height variation can make it: rough ground (cliffs, spires)
/// gets up to twice the detail of smooth ground at the same distance, one level, rather than the finest tiles out to the
/// far terrain's reach.
const MOST_ERROR: i64 = 2;

/// Canonical leaves extend one finest tile beyond the near radius, including its transition and neighbor padding.
fn needs_detail(view: &View, key: TileKey, metadata: TileMetadata) -> bool {
    let transition = view.planet.flat > 0.0 && ground_distance(view, key) <= view.planet.flat + f64::from(TILE_CELLS);
    let error = key.cell().max(i64::from(metadata.detail_error.max(0)).min(key.cell() * MOST_ERROR)) as f64 / key.cell() as f64;
    transition || cell_pixels(view, key, metadata.heights) * error > view.pixel_error
}

/// The four tiles one level finer that make up `key`.
fn children(key: TileKey) -> [TileKey; 4] {
    let level = key.level - 1;
    [(0, 0), (1, 0), (0, 1), (1, 1)].map(|(x, z)| TileKey { level, x: key.x * 2 + x, z: key.z * 2 + z })
}

/// How many pixels one of the tile's cells spans at its nearest point to the camera.
fn cell_pixels(view: &View, key: TileKey, [low, high]: [i32; 2]) -> f64 {
    let (west, north) = key.origin();
    let side = key.side() as f64;
    let near = [
        nearest(view.camera[0], west as f64, side),
        view.camera[1].clamp(f64::from(low), f64::from(high.max(low))),
        nearest(view.camera[2], north as f64, side),
    ];
    let distance = (0..3).map(|axis| (near[axis] - view.camera[axis]).powi(2)).sum::<f64>().sqrt();
    if distance < 1.0 {
        return f64::INFINITY;
    }
    key.cell() as f64 * view.scale / distance
}

/// How far the tile's nearest point lies from the camera along the ground.
fn ground_distance(view: &View, key: TileKey) -> f64 {
    let (west, north) = key.origin();
    let side = key.side() as f64;
    let near = [nearest(view.camera[0], west as f64, side), nearest(view.camera[2], north as f64, side)];
    (near[0] - view.camera[0]).hypot(near[1] - view.camera[2])
}

fn nearest(at: f64, start: f64, side: f64) -> f64 {
    at.clamp(start, start + side)
}
