//! A creature in any pose: its parts baked once, then each traced where its
//! animation places it, so turned parts are drawn as exactly as still ones.

use animation::Placement;
use content::{Content, EntityType, Look, Rgb, VOXELS_PER_SIDE, VoxelModel};

use crate::shade_facing;
use crate::view::{Vec3, View, add, dot, scale, sub, trace};

/// Ground tiles are this many voxels wide (half a block).
const TILE: f32 = VOXELS_PER_SIDE as f32 / 2.0;
/// The ground reaches this many voxels from the feet each way.
const GROUND_REACH: f32 = 60.0;
const GROUND_COLORS: [Rgb; 2] = [[92, 120, 78], [80, 106, 68]];

/// A floor under the creature in tiles that slide back as it walks, so a preview shows whether its feet slip.
#[derive(Clone, Copy)]
pub struct Ground {
    /// Blocks the feet are above it (jumping).
    pub below: f32,
    /// Blocks the creature has moved over it, along its own x and z.
    pub moved: [f32; 2],
}

pub struct PosedFigure {
    parts: Vec<PosedPart>,
}

struct PosedPart {
    model: VoxelModel,
    size: Vec3,
    /// The model's lowest corner from its joint, in voxels.
    corner: Vec3,
}

impl PosedFigure {
    pub fn new(content: &Content, entity: &EntityType, look: &Look) -> Self {
        let parts = entity
            .parts
            .iter()
            .zip(content.bake_look(entity, look))
            .map(|(part, model)| PosedPart {
                size: model.size().map(|side| side as f32),
                corner: [0, 1, 2].map(|axis| part.at[axis] as f32 - part.pivot[axis]),
                model,
            })
            .collect();
        Self { parts }
    }

    /// Looks along `direction` (the creature's own frame: x front, y up, z right) at its parts placed at
    /// `placements`, over `ground`. `center` (voxels from the feet) and `half_extent` (voxels) frame the
    /// square view, `pixels` wide; rows run top to bottom, `None` where nothing was hit.
    pub fn render(
        &self,
        placements: &[Placement],
        ground: Option<Ground>,
        direction: Vec3,
        center: Vec3,
        half_extent: f32,
        pixels: usize,
    ) -> Vec<Option<Rgb>> {
        let view = View::new(direction, center, half_extent);
        let side = VOXELS_PER_SIDE as f32;
        let placed: Vec<Placement> = placements.iter().map(|placement| Placement { at: scale(placement.at, side), ..*placement }).collect();
        (0..pixels * pixels)
            .map(|at| {
                let origin = view.ray_start(at, pixels);
                let mut nearest = ground.and_then(|ground| ground_hit(ground, origin, view.forward));
                for (part, placement) in self.parts.iter().zip(&placed) {
                    let Some(hit) = part.hit(placement, origin, view.forward) else { continue };
                    if nearest.is_none_or(|(distance, _)| hit.0 < distance) {
                        nearest = Some(hit);
                    }
                }
                nearest.map(|(_, color)| color)
            })
            .collect()
    }
}

impl PosedPart {
    /// How far along the ray it meets this part placed at `placement` (in voxels), and the color seen there.
    fn hit(&self, placement: &Placement, origin: Vec3, direction: Vec3) -> Option<(f32, Rgb)> {
        // Axes may be a little shorter than 1 (a joint filler drawn smaller), so each divides by its squared length.
        let into = |vector: Vec3| placement.axes.map(|axis| dot(axis, vector) / dot(axis, axis));
        let start = sub(into(sub(origin, placement.at)), self.corner);
        let hit = trace(&self.model, self.size, start, into(direction))?;
        let axis = placement.axes[hit.axis];
        let normal = scale(axis, hit.sign as f32 / dot(axis, axis).sqrt());
        Some((hit.distance, shade_facing(hit.color, normal)))
    }
}

/// Where the ray meets the ground, and the tile color there.
fn ground_hit(ground: Ground, origin: Vec3, direction: Vec3) -> Option<(f32, Rgb)> {
    let side = VOXELS_PER_SIDE as f32;
    let height = -ground.below * side;
    if direction[1] >= 0.0 {
        return None;
    }
    let distance = (height - origin[1]) / direction[1];
    let point = add(origin, scale(direction, distance));
    if distance <= 0.0 || point[0].abs() > GROUND_REACH || point[2].abs() > GROUND_REACH {
        return None;
    }
    let tile = |axis: usize, moved: f32| ((point[axis] + moved * side) / TILE).floor() as i64;
    let color = GROUND_COLORS[(tile(0, ground.moved[0]) + tile(2, ground.moved[1])).rem_euclid(2) as usize];
    Some((distance, shade_facing(color, [0.0, 1.0, 0.0])))
}
