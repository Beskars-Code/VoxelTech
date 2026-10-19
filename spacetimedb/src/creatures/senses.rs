//! What creatures sense, read from the server's tables: blocks through a
//! cache of the sections read so far this call (a section row holds every
//! block of it, so each is read once), and the online players in the world.

use std::cell::RefCell;
use std::collections::HashMap;

use behavior::{Block, Seen, Senses};
use spacetimedb::{ReducerContext, Table};

use super::route::player_id;
use crate::block_palette::block_palette;
use crate::definitions::content;
use crate::players::{GameMode, abilities_of, location_of, online_players};
use crate::world::{locate, section_blocks, world_type_of};

/// What each palette number is: how bodies move through it, and its variant.
pub struct Palette {
    blocks: Vec<(Block, Option<&'static str>)>,
}

impl Palette {
    pub fn new(ctx: &ReducerContext) -> Self {
        let by_variant: HashMap<&'static str, (&'static str, Block)> = content()
            .blocks()
            .flat_map(|block| {
                let kind = if block.liquid() {
                    Block::Liquid
                } else if block.passable {
                    Block::Open
                } else {
                    Block::Solid
                };
                block.variants.iter().map(move |variant| (variant.id.as_str(), (variant.id.as_str(), kind)))
            })
            .collect();
        let mut blocks = vec![(Block::Open, None); ctx.db.block_palette().count() as usize + 1];
        for row in ctx.db.block_palette().iter() {
            if let (Some(slot), Some(&(variant, kind))) = (blocks.get_mut(usize::from(row.number)), by_variant.get(row.variant.as_str())) {
                *slot = (kind, Some(variant));
            }
        }
        Self { blocks }
    }

    fn of(&self, number: u16) -> (Block, Option<&'static str>) {
        self.blocks.get(usize::from(number)).copied().unwrap_or((Block::Open, None))
    }
}

type Sectioned = Option<Vec<u16>>;

/// One world's blocks and players.
pub struct WorldSenses<'a> {
    ctx: &'a ReducerContext,
    world_id: u32,
    height: i32,
    palette: &'a Palette,
    players: Vec<Seen>,
    /// Each section read so far by chunk x, chunk z and level; None for all air.
    sections: RefCell<HashMap<(i32, i32, u8), Sectioned>>,
}

impl<'a> WorldSenses<'a> {
    pub fn new(ctx: &'a ReducerContext, world_id: u32, palette: &'a Palette) -> Self {
        let height = world_type_of(ctx, world_id).map_or(0, |world| world.height as i32);
        Self { ctx, world_id, height, palette, players: players_in(ctx, world_id), sections: RefCell::default() }
    }

    fn number(&self, [x, y, z]: [i32; 3]) -> Option<u16> {
        if y < 0 || y >= self.height {
            return None;
        }
        let (key, index) = locate([i64::from(x), i64::from(y), i64::from(z)]);
        let mut sections = self.sections.borrow_mut();
        let blocks = sections.entry(key).or_insert_with(|| section_blocks(self.ctx, self.world_id, key));
        Some(blocks.as_ref().map_or(0, |blocks| blocks[index]))
    }
}

impl Senses for WorldSenses<'_> {
    /// Below the world's floor is solid, above its top open; land not stored yet holds nothing.
    fn block(&self, at: [i32; 3]) -> Block {
        match self.number(at) {
            None if at[1] < 0 => Block::Solid,
            None => Block::Open,
            Some(number) => self.palette.of(number).0,
        }
    }

    fn variant(&self, at: [i32; 3]) -> Option<&str> {
        self.number(at).and_then(|number| self.palette.of(number).1)
    }

    fn players(&self) -> &[Seen] {
        &self.players
    }
}

/// The online players in a world, as creatures see them.
fn players_in(ctx: &ReducerContext, world_id: u32) -> Vec<Seen> {
    let body = content().player_entity().body;
    online_players(ctx)
        .into_iter()
        .filter_map(|identity| {
            let location = location_of(ctx, identity).filter(|location| location.world_id == world_id)?;
            let abilities = abilities_of(ctx, identity);
            Some(Seen {
                id: player_id(identity),
                feet: [location.x, location.y, location.z],
                width: f64::from(body.width),
                height: f64::from(body.height),
                hurtable: abilities.game_mode == GameMode::Survival && !abilities.god,
                noticed: !abilities.invisible,
            })
        })
        .collect()
}
