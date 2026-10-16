//! What the mesher needs to know about one palette entry, worked out once
//! from its baked voxel model.

use content::{BlockId, BlockLight, BlockType, Details, VOXELS_PER_SIDE, Variant, VoxelModel};

use crate::direction::{DIRECTIONS, Direction};

const SIDE: usize = VOXELS_PER_SIDE;
const LAST: usize = SIDE - 1;

/// A voxel's color packed as `0xFFRRGGBB`, or 0 when the voxel is empty.
pub type Packed = u32;

pub struct BlockShape {
    /// Whether the block hides the faces of blocks behind it.
    pub opaque: bool,
    /// Drawn as a liquid surface instead of solid faces.
    pub liquid: bool,
    /// A plant's baked model: drawn as its own voxel mesh, never as terrain faces.
    pub plant: Option<VoxelModel>,
    /// Raised details drawn on top of the faces, when the block has any.
    pub details: Option<ShapeDetails>,
    /// Whether the top and bottom faces' texture turns a random quarter turn per block.
    pub random_rotation: bool,
    /// Light the block gives off, such as a torch's.
    pub light: Option<BlockLight>,
    block: BlockId,
    blends_with: Vec<BlockId>,
    /// The atlas tile of the first face. Each direction's tile follows in direction order.
    tile_base: u32,
    voxels: Vec<Packed>,
    /// For each direction: the average color seen looking at the block from that side.
    face_colors: [Packed; 6],
}

/// A block's baked details pattern and where its tiles start in the details atlas.
pub struct ShapeDetails {
    pub pattern: Details,
    /// The details atlas tile of the first face. Each direction's tile follows in direction order.
    pub tile_base: u32,
}

impl BlockShape {
    /// `detail_tile_base` is where the block's details tiles start, used only when it has details.
    pub fn new(variant: &Variant, block: &BlockType, tile_base: u32, detail_tile_base: u32) -> Self {
        let model = variant.model.bake();
        let mut voxels = vec![0; SIDE * SIDE * SIDE];
        for z in 0..SIDE {
            for y in 0..SIDE {
                for x in 0..SIDE {
                    if let Some(color) = model.color_at(x, y, z) {
                        voxels[index([x, y, z])] = pack(color);
                    }
                }
            }
        }
        let plant = block.plant.then_some(model);
        let mut shape = Self {
            opaque: block.opaque,
            liquid: block.liquid,
            plant,
            details: block.details.as_ref().map(|details| ShapeDetails { pattern: details.bake(), tile_base: detail_tile_base }),
            random_rotation: block.random_rotation,
            light: block.light.clone(),
            block: block.id.clone(),
            blends_with: block.blends_with.clone(),
            tile_base,
            voxels,
            face_colors: [0; 6],
        };
        shape.face_colors = DIRECTIONS.map(|direction| shape.average_seen_from(direction));
        shape
    }

    /// Whether a voxel of this color glows (one of the block's light `glow` colors).
    pub fn glows(&self, color: Packed) -> bool {
        self.light.as_ref().is_some_and(|light| light.glow.iter().any(|&glow| pack(glow) == color))
    }

    /// Whether the block is drawn as terrain faces (not a liquid surface, not a plant model).
    pub fn is_terrain(&self) -> bool {
        !self.liquid && self.plant.is_none()
    }

    /// Whether this block's texture mixes with `other`'s where they meet: either names the other.
    pub fn blends_with(&self, other: &BlockShape) -> bool {
        self.block != other.block && (self.blends_with.contains(&other.block) || other.blends_with.contains(&self.block))
    }

    /// A terrain block you see through the gaps of (leaves): its flat faces are cut out.
    pub fn is_see_through(&self) -> bool {
        self.is_terrain() && !self.opaque
    }

    /// The voxel at `[x, y, z]`, 0 when empty.
    pub fn voxel(&self, position: [usize; 3]) -> Packed {
        self.voxels[index(position)]
    }

    pub fn face_color(&self, direction: Direction) -> Packed {
        self.face_colors[direction.index()]
    }

    pub fn tile(&self, direction: Direction) -> u32 {
        self.tile_base + direction.index() as u32
    }

    /// The details atlas tile of the face looking along `direction`, when the block has details.
    pub fn detail_tile(&self, direction: Direction) -> Option<u32> {
        self.details.as_ref().map(|details| details.tile_base + direction.index() as u32)
    }

    /// Average color of the first solid voxel along every line of sight from that side.
    fn average_seen_from(&self, direction: Direction) -> Packed {
        let (mut sum, mut count) = ([0u64; 3], 0u64);
        for u in 0..SIDE {
            for v in 0..SIDE {
                let seen = (0..SIDE).map(|depth| self.voxel(direction.cell(LAST - depth, u, v))).find(|&color| color != 0);
                if let Some(color) = seen {
                    for (channel, total) in sum.iter_mut().enumerate() {
                        *total += u64::from(color >> (16 - 8 * channel) & 0xFF);
                    }
                    count += 1;
                }
            }
        }
        if count == 0 {
            return 0;
        }
        pack(sum.map(|total| (total / count) as u8))
    }
}

/// A color as a voxel value: never 0, so black stays apart from empty.
pub(crate) fn pack([r, g, b]: [u8; 3]) -> Packed {
    0xFF00_0000 | u32::from(r) << 16 | u32::from(g) << 8 | u32::from(b)
}

fn index([x, y, z]: [usize; 3]) -> usize {
    x + SIDE * (y + SIDE * z)
}
