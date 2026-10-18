//! Coarse face profiles share the terrain atlas. Cutout profiles use coverage alpha;
//! ordinary opaque tiles retain their existing inverse-glow alpha.

mod coverage;
mod projection;

use std::collections::HashMap;

use content::Facing;

use crate::block_shape::BlockShape;
use crate::direction::{DIRECTIONS, Direction};

pub(crate) use coverage::CoverageTile;
use coverage::TileStore;
use projection::Projection;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CoarseClass { Opaque, Cutout, Liquid }

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct CoarseFace {
    pub tile: u16,
    pub class: CoarseClass,
    pub occludes: bool,
    /// Mean emissivity of occupied first-hit pixels; cutout texture alpha remains pure coverage.
    pub glow: u8,
}

type Faces = [Option<CoarseFace>; 6];

#[derive(Default)]
pub(crate) struct Profiles {
    terrain: HashMap<u16, Faces>,
    models: HashMap<(u16, u16, Facing), Faces>,
}

impl Profiles {
    pub fn new(shapes: &[Option<BlockShape>], base_tiles: u32) -> Result<(Self, Vec<CoverageTile>), String> {
        let mut profiles = Self::default();
        let mut tiles = TileStore::new(base_tiles)?;
        for (number, shape) in shapes.iter().enumerate().filter_map(|(number, shape)| shape.as_ref().map(|shape| (number as u16, shape))) {
            profiles.bake(number, shape, &mut tiles)?;
        }
        Ok((profiles, tiles.finish()))
    }

    fn bake(&mut self, number: u16, shape: &BlockShape, tiles: &mut TileStore) -> Result<(), String> {
        if shape.plant.is_some() { return self.bake_models(number, shape, tiles); }
        if shape.is_see_through() {
            self.terrain.insert(number, views(|direction| coverage::terrain_pixels(shape, direction), tiles)?);
        }
        Ok(())
    }

    fn bake_models(&mut self, number: u16, shape: &BlockShape, tiles: &mut TileStore) -> Result<(), String> {
        for facing in Facing::ALL {
            for part in 0..shape.footprint.parts() {
                let canonical = canonical_facing(shape, facing);
                let faces = self.model_faces(number, shape, part, canonical, tiles)?;
                self.models.insert((number, part, facing), faces);
            }
        }
        Ok(())
    }

    fn model_faces(&mut self, number: u16, shape: &BlockShape, part: u16, facing: Facing, tiles: &mut TileStore) -> Result<Faces, String> {
        if let Some(&faces) = self.models.get(&(number, part, facing)) { return Ok(faces); }
        let model = &shape.plant_model(facing).expect("a plant has its standing model").model;
        let offset = shape.footprint.offset(part, facing).expect("part comes from the footprint");
        let projection = Projection::new(shape, model, facing, offset);
        let faces = views(|direction| projection.pixels(direction), tiles)?;
        self.models.insert((number, part, facing), faces);
        Ok(faces)
    }

    pub fn face(&self, number: u16, part: u16, facing: Facing, face: u8, model: bool) -> Option<CoarseFace> {
        let faces = if model { self.models.get(&(number, part, facing))? } else { self.terrain.get(&number)? };
        faces.get(usize::from(face)).copied().flatten()
    }
}

fn canonical_facing(shape: &BlockShape, facing: Facing) -> Facing {
    match facing {
        Facing::Down => Facing::Up,
        Facing::North if shape.wall.is_none() => Facing::Up,
        _ => facing,
    }
}

/// Packed faces are -X,+X,-Y,+Y,-Z,+Z; atlas directions are the reverse within each pair.
pub(crate) fn direction(face: u8) -> Option<Direction> {
    DIRECTIONS.get(usize::from(face ^ 1)).copied()
}

fn views(mut pixels: impl FnMut(Direction) -> coverage::FaceImage, tiles: &mut TileStore) -> Result<Faces, String> {
    let mut faces = [None; 6];
    for (face, slot) in faces.iter_mut().enumerate() {
        let image = pixels(direction(face as u8).expect("six packed faces"));
        if image.pixels.chunks_exact(4).all(|pixel| pixel[3] == 0) { continue; }
        *slot = Some(CoarseFace { tile: tiles.insert(image.pixels)?, class: CoarseClass::Cutout, occludes: false, glow: image.glow });
    }
    Ok(faces)
}
