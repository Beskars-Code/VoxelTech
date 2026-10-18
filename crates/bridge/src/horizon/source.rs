//! Immutable generated source and the shared palette's authoritative coarse profiles.

use std::sync::Arc;

use content::Content;
use mesher::Mesher;
use worldgen::generate::{Palette, WorldPlan};

pub(super) struct Horizon {
    pub plan: WorldPlan,
    pub mesher: Arc<Mesher>,
    pub half_size: i32,
    pub height: i32,
}

impl Horizon {
    pub fn new(content: &Content, entries: Vec<(u16, String)>, seed: u64, mesher: Arc<Mesher>) -> Result<Self, String> {
        let world = content.home_world_type();
        if !(1..=u32::from(u16::MAX)).contains(&world.height) {
            return Err("horizon height must fit 1..65535 world blocks".into());
        }
        let palette = Palette::new(entries.into_iter().map(|(number, id)| (id, number)));
        Ok(Self {
            plan: WorldPlan::new(content, world, seed, &palette)?,
            mesher,
            half_size: (world.size / 2) as i32,
            height: world.height as i32,
        })
    }
}
