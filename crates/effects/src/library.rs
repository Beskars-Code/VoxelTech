//! Every effect's emitters and the shapes their particles take, baked once from
//! the content. Each emitter owns its shapes: its own list, or a single white
//! voxel when it lists none.

use std::collections::HashMap;
use std::ops::Range;

use content::{Content, Emitter, VoxelModel};

use crate::EffectRef;

/// A shape particles take, and how it is drawn.
pub struct Shape {
    pub model: VoxelModel,
    /// Its emitter's particles are see-through (`opacity` below 1, smoke): drawn blended, not solid.
    pub see_through: bool,
}

pub(crate) struct Library {
    /// Every effect's emitters, one after another.
    pub(crate) emitters: Vec<Emitter>,
    /// The shapes each emitter's particles pick from, in `shapes`.
    pub(crate) emitter_shapes: Vec<Range<usize>>,
    /// Each effect's emitters in `emitters`.
    pub(crate) effects: Vec<Range<usize>>,
    pub(crate) by_id: HashMap<String, EffectRef>,
    pub(crate) shapes: Vec<Shape>,
}

impl Library {
    pub(crate) fn new(content: &Content) -> Self {
        let mut library =
            Self { emitters: Vec::new(), emitter_shapes: Vec::new(), effects: Vec::new(), by_id: HashMap::new(), shapes: Vec::new() };
        for effect in content.effects() {
            let start = library.emitters.len();
            for emitter in &effect.emitters {
                library.add_emitter(emitter);
            }
            library.by_id.insert(effect.id.to_string(), EffectRef(library.effects.len()));
            library.effects.push(start..library.emitters.len());
        }
        library
    }

    fn add_emitter(&mut self, emitter: &Emitter) {
        let first = self.shapes.len();
        let see_through = emitter.opacity < 1.0;
        let models: Vec<VoxelModel> = if emitter.shapes.is_empty() {
            vec![VoxelModel::voxel([255, 255, 255])]
        } else {
            emitter.shapes.iter().map(|shape| shape.bake()).collect()
        };
        self.shapes.extend(models.into_iter().map(|model| Shape { model, see_through }));
        self.emitter_shapes.push(first..self.shapes.len());
        self.emitters.push(emitter.clone());
    }
}
