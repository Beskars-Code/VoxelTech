//! Game modes and abilities. Creative turns every ability on, survival turns
//! them off; operators can flip one ability at a time (`/fly`, `/god`,
//! `/invisible`). The game reads this table: it only flies when the server says so.

use spacetimedb::{Identity, ReducerContext, SpacetimeType, Table};

use super::location::check_survival_height;

#[derive(SpacetimeType, Clone, Copy, PartialEq, Eq, Debug)]
pub enum GameMode {
    Survival,
    Creative,
}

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
}

impl PlayerAbilities {
    /// The abilities a game mode starts with.
    pub fn of_mode(identity: Identity, game_mode: GameMode) -> Self {
        let creative = game_mode == GameMode::Creative;
        Self { identity, game_mode, can_fly: creative, god: creative, invisible: creative }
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
    if abilities.game_mode == GameMode::Survival { check_survival_height(ctx, abilities.identity)?; }
    if ctx.db.player_abilities().identity().find(abilities.identity).is_some() {
        ctx.db.player_abilities().identity().update(abilities);
    } else {
        ctx.db.player_abilities().insert(abilities);
    }
    Ok(())
}
