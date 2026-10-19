//! What far terrain needs to know about each palette entry: how solid it is, the atlas tile of each
//! face, and whether its tiles hold glow.

use std::collections::{HashMap, HashSet};

use content::{Facing, FluidState};
use mesher::{CoarseClass, CoarseFace, Mesher};

pub(crate) type BlockKey = u64;

pub(crate) fn block_key(number: u16, part: u16, facing: Facing) -> BlockKey {
    if number == 0 { return 0; }
    u64::from(number) | u64::from(part) << 16 | u64::from(facing.number()) << 32
}

/// How solid a block is. A cell takes the most solid block inside it.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub(crate) enum Solidity {
    /// Air, and plants and models (torches, grass tufts), which far terrain leaves out like near terrain does past 150 m.
    Empty = 0,
    Liquid = 1,
    /// Opaque blocks and leaves: far away, a canopy reads as a solid mass.
    Solid = 2,
}

#[derive(Clone, Copy)]
pub(crate) struct Fluid {
    pub family: u16,
    pub state: FluidState,
    pub see_through: bool,
}

#[derive(Clone, Copy)]
pub(crate) struct Block {
    pub solidity: Solidity,
    /// One atlas tile per direction, in the mesher's order: +X, -X, +Y, -Y, +Z, -Z.
    pub tiles: [u16; 6],
    /// Whether the tiles' alpha holds glow; leaves' tiles hold coverage there instead.
    pub glows: bool,
    pub random_rotation: bool,
    pub opaque: bool,
    pub fluid: Option<Fluid>,
}

const EMPTY: Block = Block { solidity: Solidity::Empty, tiles: [0; 6], glows: false, random_rotation: false, opaque: false, fluid: None };

/// The cells below the world: solid, so nothing shows from underneath.
pub(crate) const FLOOR: BlockKey = BlockKey::MAX;
const FLOOR_BLOCK: Block = Block { solidity: Solidity::Solid, tiles: [0; 6], glows: false, random_rotation: false, opaque: true, fluid: None };

pub(crate) struct BlockTable {
    blocks: HashMap<BlockKey, Block>,
    blends: HashSet<(u16, u16)>,
}

impl BlockTable {
    pub fn new(mesher: &Mesher, numbers: impl Iterator<Item = u16>) -> Self {
        let numbers: Vec<_> = numbers.collect();
        let fluids = fluid_profiles(mesher, &numbers);
        let mut blocks = HashMap::new();
        for &number in &numbers {
            for part in 0..mesher.parts(number) {
                for facing in Facing::ALL {
                    blocks.insert(block_key(number, part, facing), describe(mesher, number, part, facing, fluids.get(&number).copied()));
                }
            }
        }
        Self { blocks, blends: blend_pairs(mesher, &numbers) }
    }

    pub fn get(&self, block: impl Into<BlockKey>) -> Block {
        let block = block.into();
        if block == FLOOR {
            return FLOOR_BLOCK;
        }
        self.blocks.get(&block).copied().unwrap_or(EMPTY)
    }

    pub fn blends(&self, a: BlockKey, b: BlockKey) -> bool {
        self.blends.contains(&(a as u16, b as u16))
    }
}

fn blend_pairs(mesher: &Mesher, numbers: &[u16]) -> HashSet<(u16, u16)> {
    let mut blends = HashSet::new();
    for (index, &a) in numbers.iter().enumerate() {
        for &b in &numbers[index + 1..] {
            if mesher.blends_with(a, b) { blends.extend([(a, b), (b, a)]); }
        }
    }
    blends
}

fn fluid_profiles(mesher: &Mesher, numbers: &[u16]) -> HashMap<u16, Fluid> {
    let mut families = Vec::new();
    let mut profiles = HashMap::new();
    for &number in numbers {
        let Some(state) = mesher.fluid_state(number) else { continue; };
        let family = match families.iter().copied().find(|&family| mesher.same_block(number, family)) {
            Some(family) => family,
            None => { families.push(number); number }
        };
        profiles.insert(number, Fluid { family, state, see_through: mesher.fluid_see_through(number) });
    }
    profiles
}

fn describe(mesher: &Mesher, number: u16, part: u16, facing: Facing, fluid: Option<Fluid>) -> Block {
    // The mesher's coarse faces count -X, +X, -Y, +Y, -Z, +Z: each direction's index with its lowest bit flipped.
    let faces: [_; 6] = std::array::from_fn(|direction| mesher.coarse_face(number, part, facing, (direction ^ 1) as u8));
    let Some(first) = faces[0] else { return EMPTY };
    let see_through = mesher.is_see_through(number);
    let Some(solidity) = solidity_of(mesher, number, first.class, see_through) else { return EMPTY };
    let Some(tiles) = face_tiles(faces) else { return EMPTY };
    Block { solidity, tiles, glows: mesher.glows(number) && !see_through, random_rotation: mesher.random_rotation(number), opaque: !see_through && first.class == CoarseClass::Opaque, fluid }
}

/// How solid a block reads far away: liquid, or solid when opaque or see-through; `None` for plants and models.
fn solidity_of(mesher: &Mesher, number: u16, class: CoarseClass, see_through: bool) -> Option<Solidity> {
    if mesher.is_liquid(number) {
        Some(Solidity::Liquid)
    } else if see_through || class == CoarseClass::Opaque {
        Some(Solidity::Solid)
    } else {
        None
    }
}

/// The atlas tile of each of the six faces, or `None` when a direction has no face.
fn face_tiles(faces: [Option<CoarseFace>; 6]) -> Option<[u16; 6]> {
    let mut tiles = [0; 6];
    for (tile, face) in tiles.iter_mut().zip(faces) {
        *tile = face?.tile;
    }
    Some(tiles)
}
