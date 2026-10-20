use serde::Deserialize;

use crate::model::space::{Face, Region, check_scale};
use crate::model::voxel_model::VoxelModel;

const DEEPEST: u8 = 15;

/// Carves uneven dips up to `depth` voxels into the chosen faces (all six by
/// default), so the surface has real relief instead of painted detail.
#[derive(Clone, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct ReliefStep {
    depth: u8,
    scale: f32,
    seed: u32,
    #[serde(default = "all_faces")]
    faces: Vec<Face>,
}

fn all_faces() -> Vec<Face> {
    Face::ALL.to_vec()
}

impl ReliefStep {
    pub(crate) fn depth(&self) -> u8 {
        self.depth
    }

    pub(crate) fn check(&self) -> Result<(), String> {
        if self.depth == 0 || self.depth > DEEPEST {
            return Err(format!("'depth' must be from 1 to {DEEPEST}, found {}", self.depth));
        }
        if self.faces.is_empty() {
            return Err("'faces' must list at least one face, or be left out for all six".to_string());
        }
        check_scale(self.scale)
    }

    pub(crate) fn apply(&self, model: &mut VoxelModel) {
        for &face in &self.faces {
            self.carve(model, face);
        }
    }

    fn carve(&self, model: &mut VoxelModel, face: Face) {
        let seed = self.seed ^ face.salt();
        let size = model.size();
        for voxel in Region::whole(size).voxels() {
            let (u, v) = face.across(voxel);
            let noise = model.noise(seed, [u, v, 0.0], self.scale);
            let cut = (noise * (self.depth + 1) as f32) as usize;
            if face.depth(voxel, size) < cut {
                model.set(voxel, 0);
            }
        }
    }
}
