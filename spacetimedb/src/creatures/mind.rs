//! What each creature keeps in mind (its health, its goal, how it feels about a
//! player) and when it thinks next. Private, so players never see a
//! creature's health.

use behavior::{Feeling, Mind};
use spacetimedb::{Identity, SpacetimeType, Timestamp};

use super::route::{identity_of, player_id};

#[derive(SpacetimeType, Clone, Copy, Debug, PartialEq, Eq)]
pub enum Mood {
    Calm,
    Afraid,
    Angry,
}

#[spacetimedb::table(accessor = creature_mind)]
#[derive(Clone)]
pub struct CreatureMind {
    #[primary_key]
    pub creature_id: u64,
    /// When it thinks next, in microseconds since the Unix epoch.
    #[index(btree)]
    pub think_at: i64,
    pub world_id: u32,
    pub health: f32,
    /// What it does (`behavior::Mind::goal`), until when (seconds since the Unix epoch).
    pub goal: String,
    pub until: f64,
    /// How it feels about `toward`, until `mood_until`.
    pub mood: Mood,
    pub toward: Option<Identity>,
    pub mood_until: f64,
    pub hurt_at: f64,
    pub bit_at: f64,
    /// It appeared by itself, so it leaves once no player is near (one from a spawn egg stays).
    pub natural: bool,
}

impl CreatureMind {
    pub fn new(creature_id: u64, world_id: u32, health: f32, natural: bool, now: Timestamp) -> Self {
        Self {
            creature_id,
            think_at: now.to_micros_since_unix_epoch(),
            world_id,
            health,
            goal: String::new(),
            until: 0.0,
            mood: Mood::Calm,
            toward: None,
            mood_until: 0.0,
            hurt_at: 0.0,
            bit_at: 0.0,
            natural,
        }
    }

    /// The mind as the creature brain reads it.
    pub fn mind(&self) -> Mind {
        let feeling = match (self.mood, self.toward) {
            (Mood::Afraid, Some(player)) => Feeling::Afraid { of: player_id(player), until: self.mood_until },
            (Mood::Angry, Some(player)) => Feeling::Angry { at: player_id(player), until: self.mood_until },
            _ => Feeling::Calm,
        };
        Mind { health: self.health, goal: self.goal.clone(), until: self.until, feeling, hurt_at: self.hurt_at, bit_at: self.bit_at }
    }

    /// The same creature with `mind` in mind, thinking next `think_in` seconds after `now`.
    pub fn with(self, mind: &Mind, now: Timestamp, think_in: f64) -> Self {
        let (mood, toward, mood_until) = match mind.feeling {
            Feeling::Calm => (Mood::Calm, None, 0.0),
            Feeling::Afraid { of, until } => (Mood::Afraid, Some(identity_of(of)), until),
            Feeling::Angry { at, until } => (Mood::Angry, Some(identity_of(at)), until),
        };
        Self {
            think_at: now.to_micros_since_unix_epoch() + (think_in.max(0.0) * 1e6) as i64,
            health: mind.health,
            goal: mind.goal.clone(),
            until: mind.until,
            mood,
            toward,
            mood_until,
            hurt_at: mind.hurt_at,
            bit_at: mind.bit_at,
            ..self
        }
    }
}
