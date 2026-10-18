//! What a creature can learn about the world: blocks and players. The server
//! reads them from its tables; a separate program would read them from its
//! subscription.

/// What fills a block, as far as moving through it goes.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Block {
    /// Air, or anything a body passes through (grass, flowers).
    Open,
    Solid,
    /// Water: walking creatures keep out of it.
    Liquid,
}

/// A player, as the server knows them.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub struct PlayerId(pub [u8; 32]);

/// A player in the creature's world.
#[derive(Clone, Copy, Debug)]
pub struct Seen {
    pub id: PlayerId,
    /// The point between their feet.
    pub feet: [f64; 3],
    /// Their hitbox's width and height, in blocks.
    pub width: f64,
    pub height: f64,
    /// Creatures can hurt them: survival mode, and no god mode.
    pub hurtable: bool,
    /// Creatures notice them: not invisible.
    pub noticed: bool,
}

impl Seen {
    pub fn eyes(&self) -> [f64; 3] {
        [self.feet[0], self.feet[1] + self.height * 0.9, self.feet[2]]
    }
}

pub trait Senses {
    /// What fills the block at `at` (x east, y up, z south). Land not stored yet holds nothing (open).
    fn block(&self, at: [i32; 3]) -> Block;
    /// The block variant at `at`, such as `voxeltech:grass_block`; None for air.
    fn variant(&self, at: [i32; 3]) -> Option<&str>;
    /// The players in the creature's world.
    fn players(&self) -> &[Seen];
}
