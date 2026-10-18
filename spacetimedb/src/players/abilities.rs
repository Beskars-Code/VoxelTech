//! Game modes and abilities. Creative turns every ability on, survival turns
//! them off; operators can flip one ability at a time (`/fly`, `/god`,
//! `/invisible`) and set how fast a player moves (`/speed`). The game reads
//! this table: it only flies when the server says so.

use spacetimedb::{Identity, ReducerContext, SpacetimeType, Table};

use super::location::check_survival_height;

#[derive(SpacetimeType, Clone, Copy, PartialEq, Eq, Debug)]
pub enum GameMode {
    Survival,
    Creative,
}

/// The `speed` of a player moving normally, and the most `/speed` gives.
pub const NORMAL_SPEED: u8 = 1;
pub const MOST_SPEED: u8 = 10;

#[spacetimedb::table(accessor = player_abilities, public)]
#[derive(Clone)]
pub struct PlayerAbilities {
    #[primary_key]
    pub identity: Identity,
    pub game_mode: GameMode,
    /// May fly (double-tap Space in the game).
    pub can_fly: bool,
    /// Takes no damage.
    pub god: bool,
    /// Creatures do not notice them.
    pub invisible: bool,
    /// Multiplies walking, running and flying speed (not jumping), from
    /// NORMAL_SPEED to MOST_SPEED. Game modes keep it.
    #[default(1)]
    pub speed: u8,
}

impl PlayerAbilities {
    /// The abilities a game mode starts with.
    pub fn of_mode(identity: Identity, game_mode: GameMode) -> Self {
        let creative = game_mode == GameMode::Creative;
        Self { identity, game_mode, can_fly: creative, god: creative, invisible: creative, speed: NORMAL_SPEED }
    }
}

/// New players start in survival.
pub fn give_abilities(ctx: &ReducerContext, identity: Identity) {
    if ctx.db.player_abilities().identity().find(identity).is_none() {
        ctx.db.player_abilities().insert(PlayerAbilities::of_mode(identity, GameMode::Survival));
    }
}

pub fn abilities_of(ctx: &ReducerContext, identity: Identity) -> PlayerAbilities {
    ctx.db
        .player_abilities()
        .identity()
        .find(identity)
        .unwrap_or_else(|| PlayerAbilities::of_mode(identity, GameMode::Survival))
}

pub fn save_abilities(ctx: &ReducerContext, abilities: PlayerAbilities) -> Result<(), String> {
    // Only switching into survival checks the height; /fly, /speed and the like keep the mode.
    let stored = ctx.db.player_abilities().identity().find(abilities.identity);
    let entering_survival = stored.as_ref().map(|row| row.game_mode) != Some(GameMode::Survival);
    if abilities.game_mode == GameMode::Survival && entering_survival { check_survival_height(ctx, abilities.identity)?; }
    if stored.is_some() {
        ctx.db.player_abilities().identity().update(abilities);
    } else {
        ctx.db.player_abilities().insert(abilities);
    }
    Ok(())
}
