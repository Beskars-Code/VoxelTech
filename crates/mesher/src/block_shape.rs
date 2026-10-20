//! What the mesher needs to know about one palette entry, worked out once
//! from its baked voxel model.

use content::{BlockId, BlockLight, BlockType, Details, Facing, FluidState, Footprint, Glow, Surface, Surfaces, VOXELS_PER_SIDE, Variant, VoxelModel};

use crate::direction::{DIRECTIONS, Direction};
use crate::rotation::AxisRotation;

const SIDE: usize = VOXELS_PER_SIDE;
const LAST: usize = SIDE - 1;

/// A voxel's color packed as `0xFFRRGGBB`, or 0 when the voxel is empty.
pub type Packed = u32;

pub struct BlockShape {
    /// Whether the block hides the faces of blocks behind it.
    pub opaque: bool,
    /// Drawn as a liquid surface instead of solid faces.
    pub liquid: bool,
    /// A fluid's cell: how full it is, and whether the water material draws it or terrain faces do (lava).
    pub fluid: Option<ShapeFluid>,
    /// A plant's baked model: drawn as its own voxel mesh, never as terrain faces.
    pub plant: Option<PlantForm>,
    /// A plant's baked model on a wall (a wall torch), facing north, when it has one.
    pub wall: Option<PlantForm>,
    /// The cells the block takes: its model, drawn from its first, covers them all.
    pub footprint: Footprint,
    /// Raised details drawn on top of the faces, when the block has any.
    pub details: Option<ShapeDetails>,
    /// Whether the top and bottom faces' texture turns a random quarter turn per block.
    pub random_rotation: bool,
    /// The relief edge band extended into touching variants of this block; zero opts out.
    pub connection_depth: u8,
    /// Light the block gives off, such as a torch's.
    pub light: Option<BlockLight>,
    /// Colors that glow by themselves, without giving light.
    glow: Vec<Glow>,
    /// How its voxels take light, by color.
    surfaces: Surfaces,
    block: BlockId,
    blends_with: Vec<BlockId>,
    /// The atlas tile of the first face. Each direction's tile follows in direction order.
    tile_base: u32,
    voxels: Vec<Packed>,
    /// For each direction: the average color seen looking at the block from that side.
    face_colors: [Packed; 6],
}

/// A fluid cell as drawn: its surface stands at its state's height.
#[derive(Clone, Copy)]
pub struct ShapeFluid {
    pub state: FluidState,
    pub see_through: bool,
    pub appearance: content::FluidAppearance,
}

/// One of a plant's baked models, with the box its voxels fill (lowest and highest voxels; `None` when it has
/// none), worked out once for aiming.
pub struct PlantForm {
    pub model: VoxelModel,
    pub bounds: Option<([usize; 3], [usize; 3])>,
}

impl PlantForm {
    fn new(model: VoxelModel) -> Self {
        let bounds = model.bounds();
        Self { model, bounds }
    }
}

/// A block's baked details pattern and where its tiles start in the details atlas.
pub struct ShapeDetails {
    pub pattern: Details,
    rotation: AxisRotation,
    /// The details atlas tile of the first face. Each direction's tile follows in direction order.
    pub tile_base: u32,
}

impl BlockShape {
    /// `detail_tile_base` is where the block's details tiles start, used only when it has details.
    pub fn new(variant: &Variant, block: &BlockType, tile_base: u32, detail_tile_base: u32, rotation: AxisRotation) -> Self {
        let model = variant.model.bake();
        let mut voxels = vec![0; SIDE * SIDE * SIDE];
        for z in 0..SIDE {
            for y in 0..SIDE {
                for x in 0..SIDE {
                    let [source_x, source_y, source_z] = rotation.unrotate([x as i32, y as i32, z as i32], LAST as i32).map(|value| value as usize);
                    if let Some(color) = model.color_at(source_x, source_y, source_z) {
                        voxels[index([x, y, z])] = pack(color);
                    }
                }
            }
        }
        let details = variant.details.as_ref().map(|details| ShapeDetails { pattern: details.bake(&model), rotation, tile_base: detail_tile_base });
        let plant = block.plant.then(|| PlantForm::new(model));
        let mut shape = Self {
            opaque: block.opaque,
            liquid: block.liquid(),
            fluid: block.fluid.as_ref().zip(variant.fluid).map(|(fluid, state)| ShapeFluid { state, see_through: fluid.see_through, appearance: fluid.appearance }),
            plant,
            wall: variant.wall.as_ref().map(|wall| PlantForm::new(wall.bake())),
            footprint: block.footprint,
            details,
            random_rotation: block.random_rotation,
            connection_depth: block.connects.then(|| variant.model.relief_depth()).unwrap_or(0),
            light: block.light.clone(),
            glow: variant.glow.clone(),
            surfaces: variant.surfaces.clone(),
            block: block.id.clone(),
            blends_with: block.blends_with.clone(),
            tile_base,
            voxels,
            face_colors: [0; 6],
        };
        shape.face_colors = DIRECTIONS.map(|direction| shape.average_seen_from(direction));
        shape
    }

    /// The model a plant shows facing `facing`: its wall model on a side when it has one, otherwise its own
    /// (turned to the facing). `None` for blocks that are not plants.
    pub fn plant_model(&self, facing: Facing) -> Option<&PlantForm> {
        match &self.wall {
            Some(wall) if facing.is_side() => Some(wall),
            _ => self.plant.as_ref(),
        }
    }

    /// How brightly a voxel of this color glows, from 0 (not at all) to 255: a light's `glow`
    /// colors 255, the block's own `glow` colors their strength, the brighter of the two.
    pub fn glow(&self, color: Packed) -> u8 {
        if self.light.as_ref().is_some_and(|light| light.glow.iter().any(|&glow| pack(glow) == color)) {
            return 255;
        }
        let own = self.glow.iter().filter(|glow| pack(glow.color) == color);
        own.map(|glow| (glow.strength * 255.0).round() as u8).max().unwrap_or(0)
    }

    /// How a voxel of this color takes light.
    pub fn surface(&self, color: Packed) -> Surface {
        self.surfaces.of([(color >> 16) as u8, (color >> 8) as u8, color as u8])
    }

    /// Whether the block is drawn as terrain faces (not a liquid surface, not a plant model).
    pub fn is_terrain(&self) -> bool {
        !self.liquid && self.plant.is_none()
    }

    /// Whether `other` is a variant of the same block (water flowing beside a water source).
    pub fn same_block(&self, other: &BlockShape) -> bool {
        self.block == other.block
    }

    /// Whether this block's texture mixes with `other`'s where they meet: either names the other.
    pub fn blends_with(&self, other: &BlockShape) -> bool {
        self.block != other.block && (self.blends_with.contains(&other.block) || other.blends_with.contains(&self.block))
    }

    /// Whether some of its colors glow, by themselves or as a light's glass.
    pub fn glows(&self) -> bool {
        self.light.is_some() || !self.glow.is_empty()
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

impl ShapeDetails {
    pub fn at(&self, direction: Direction, voxel: [usize; 3]) -> (u8, content::Rgb) {
        let normal = self.rotation.unrotate(direction.step(), 0);
        let axis = normal.iter().position(|&value| value != 0).expect("a rotated face has one normal axis");
        let period = (SIDE * content::DETAIL_PATTERN_BLOCKS) as i32;
        let local = self.rotation.unrotate(voxel.map(|value| value as i32), LAST as i32);
        self.pattern.at(axis, normal[axis] > 0, local.map(|value| value.rem_euclid(period) as usize))
    }
}

/// A color as a voxel value: never 0, so black stays apart from empty.
pub(crate) fn pack([r, g, b]: [u8; 3]) -> Packed {
    0xFF00_0000 | u32::from(r) << 16 | u32::from(g) << 8 | u32::from(b)
}

fn index([x, y, z]: [usize; 3]) -> usize {
    x + SIDE * (y + SIDE * z)
}
