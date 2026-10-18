//! What a creature keeps in mind between thoughts. The caller stores it (the
//! server in a private table, so players never see a creature's health).

use crate::senses::PlayerId;

#[derive(Clone, Debug, Default)]
pub struct Mind {
    pub health: f32,
    /// The goal it is doing (a goal's name, `flee`, `fight`), empty for none.
    pub goal: String,
    /// When that goal ends, in seconds (UTC).
    pub until: f64,
    pub feeling: Feeling,
    /// When a player last hurt it, and when it last bit, in seconds (UTC).
    pub hurt_at: f64,
    pub bit_at: f64,
}

/// How it feels about a player.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub enum Feeling {
    #[default]
    Calm,
    /// Runs from them until `until`.
    Afraid { of: PlayerId, until: f64 },
    /// Goes for them until `until`.
    Angry { at: PlayerId, until: f64 },
}

impl Mind {
    /// A new creature of `health`, with nothing on its mind.
    pub fn new(health: f32) -> Self {
        Self { health, ..Self::default() }
    }
}
