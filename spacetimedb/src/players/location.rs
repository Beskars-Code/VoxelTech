//! Where each player is, as their game reports it about ten times a second,
//! and kept after they leave so they come back where they were. Block edits
//! check reach and overlap against it. The server does not run movement yet
//! and does not limit how fast a player goes (`/speed` and, later, items make
//! them faster), but it can move a player (`move_player`): the game follows.

use content::WorldType;
use spacetimedb::{Identity, ReducerContext, Table};

use super::{GameMode, abilities_of};
use crate::world::{spawn_of, world_type_of};
use crate::world_items::pick_up_near;

/// Report margins below the floor and, in survival, above the world's top, in blocks.
const BELOW_FLOOR: f64 = 64.0;
const ABOVE_TOP: f64 = 256.0;
/// How far from the world's spawn a new player's first report may be, in blocks.
const SPAWN_ROOM: f64 = 4.0;

#[spacetimedb::table(accessor = player_location, public)]
pub struct PlayerLocation {
    #[primary_key]
    pub identity: Identity,
    pub world_id: u32,
    /// The point between the feet, in blocks: x east, y up, z south.
    pub x: f64,
    pub y: f64,
    pub z: f64,
    /// How many times the server moved this player. Their game jumps to the
    /// location when this rises, and sends it back with every report.
    #[default(0)]
    pub moves: u32,
}

/// The game's own position. `moves` is the last server move the game applied:
/// a report sent before it saw a newer move is ignored, so it cannot undo it.
/// A report from another world is refused, and the player is sent back to their last location.
#[spacetimedb::reducer]
pub fn report_location(ctx: &ReducerContext, world_id: u32, x: f64, y: f64, z: f64, moves: u32) -> Result<(), String> {
    check_location(ctx, ctx.sender(), world_id, [x, y, z])?;
    match location_of(ctx, ctx.sender()) {
        Some(row) => {
            apply_report(ctx, row, world_id, [x, y, z], moves);
            Ok(())
        }
        None => first_report(ctx, world_id, [x, y, z]),
    }
}

/// A known player's report: ignored from before a server move, refused (and the
/// player sent back) from another world, stored otherwise, and then they pick
/// up the items lying at their feet.
fn apply_report(ctx: &ReducerContext, row: PlayerLocation, world_id: u32, [x, y, z]: [f64; 3], moves: u32) {
    if row.moves != moves {
        return;
    }
    if row.world_id != world_id {
        put(ctx, row.identity, row.world_id, [row.x, row.y, row.z]);
        return;
    }
    let identity = row.identity;
    ctx.db.player_location().identity().update(PlayerLocation { world_id, x, y, z, ..row });
    pick_up_near(ctx, identity, world_id, [x, y, z]);
}

/// A new player's first report, which must be where new players arrive.
fn first_report(ctx: &ReducerContext, world_id: u32, [x, y, z]: [f64; 3]) -> Result<(), String> {
    if !at_spawn(ctx, world_id, [x, y, z]) {
        return Err("a new player starts at the world's spawn".to_string());
    }
    ctx.db.player_location().insert(PlayerLocation { identity: ctx.sender(), world_id, x, y, z, moves: 0 });
    Ok(())
}

/// Whether a new player's first report is where new players arrive: the world's spawn.
fn at_spawn(ctx: &ReducerContext, world_id: u32, [x, _, z]: [f64; 3]) -> bool {
    spawn_of(ctx, world_id).is_some_and(|(spawn_x, spawn_z)| (x - spawn_x as f64 - 0.5).hypot(z - spawn_z as f64 - 0.5) <= SPAWN_ROOM)
}

pub fn location_of(ctx: &ReducerContext, identity: Identity) -> Option<PlayerLocation> {
    ctx.db.player_location().identity().find(identity)
}

/// The saved location of every player in this world, online or not.
pub fn locations_in(ctx: &ReducerContext, world_id: u32) -> Vec<PlayerLocation> {
    ctx.db.player_location().iter().filter(|row| row.world_id == world_id).collect()
}

/// Moves a player to where they already are, like `move_player` but with no range to refuse (it
/// is their own saved spot), so their game holds them still until the ground there loads.
pub fn hold_player(ctx: &ReducerContext, location: &PlayerLocation) {
    put(ctx, location.identity, location.world_id, [location.x, location.y, location.z]);
}

/// Puts a player somewhere, online or not; their game jumps there, or they arrive there next time.
pub fn move_player(ctx: &ReducerContext, identity: Identity, world_id: u32, [x, y, z]: [f64; 3]) -> Result<(), String> {
    check_location(ctx, identity, world_id, [x, y, z])?;
    let world_type = world_type_of(ctx, world_id)?;
    let half = f64::from(world_type.size) / 2.0;
    if !(-half..half).contains(&x) || !(-half..half).contains(&z) {
        return Err(format!("{x} {z} is past the edge of {}", world_type.id));
    }
    let ceiling = creative_ceiling(ctx, identity, world_type).unwrap_or(f64::from(world_type.height));
    if !(0.0..ceiling).contains(&y) {
        return Err(format!("height {y} is outside the world (0 to {ceiling})"));
    }
    put(ctx, identity, world_id, [x, y, z]);
    Ok(())
}

/// Moves a player's saved location and raises their move count, so their game jumps there.
fn put(ctx: &ReducerContext, identity: Identity, world_id: u32, [x, y, z]: [f64; 3]) {
    match location_of(ctx, identity) {
        Some(row) => {
            ctx.db.player_location().identity().update(PlayerLocation { world_id, x, y, z, moves: row.moves.wrapping_add(1), ..row });
        }
        None => {
            ctx.db.player_location().insert(PlayerLocation { identity, world_id, x, y, z, moves: 1 });
        }
    }
}

/// A location inside the world's edges (a block to spare for a player standing at
/// the edge), from a little below its floor to well above its top for flying players.
fn check_location(ctx: &ReducerContext, identity: Identity, world_id: u32, [x, y, z]: [f64; 3]) -> Result<(), String> {
    if ![x, y, z].iter().all(|value| value.is_finite()) {
        return Err("a location must be numbers".to_string());
    }
    let world_type = world_type_of(ctx, world_id)?;
    let half = f64::from(world_type.size) / 2.0;
    let ceiling = creative_ceiling(ctx, identity, world_type).unwrap_or(survival_report_ceiling(world_type));
    if x.abs() > half + 1.0 || z.abs() > half + 1.0 || !(-BELOW_FLOOR..ceiling).contains(&y) {
        return Err(format!("({x}, {y}, {z}) is outside {}", world_type.id));
    }
    Ok(())
}

fn creative_ceiling(ctx: &ReducerContext, identity: Identity, world_type: &WorldType) -> Option<f64> {
    if abilities_of(ctx, identity).game_mode != GameMode::Creative { return None; }
    Some(survival_report_ceiling(world_type).max(2.0 * f64::from(world_type.size)))
}

fn survival_report_ceiling(world_type: &WorldType) -> f64 {
    f64::from(world_type.height) + ABOVE_TOP
}

pub(super) fn check_survival_height(ctx: &ReducerContext, identity: Identity) -> Result<(), String> {
    let Some(location) = location_of(ctx, identity) else { return Ok(()); };
    let ceiling = survival_report_ceiling(world_type_of(ctx, location.world_id)?);
    if !(-BELOW_FLOOR..ceiling).contains(&location.y) {
        return Err(format!("return to height {} or higher, and below {ceiling}, before switching to survival", -BELOW_FLOOR));
    }
    Ok(())
}
