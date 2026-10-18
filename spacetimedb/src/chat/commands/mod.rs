//! Chat commands. Each command is one entry in `COMMANDS`: its name, how to
//! use it, what it does, whether it needs an operator, and the function that
//! runs it. A new command is one function and one entry.

mod abilities;
mod blocks;
mod creatures;
mod map;
mod operators;
mod teleport;
mod time;
mod weather;

use spacetimedb::{Identity, ReducerContext, Table};

use crate::definitions::content;
use crate::players::{find_player, is_operator, location_of, name_of};
use crate::world::{world, world_spawn};

/// What a command answers: a line for the player, or why it was refused.
pub type Outcome = Result<String, String>;

pub struct Command {
    pub name: &'static str,
    /// The arguments, such as `<creative|survival> [player]`.
    pub usage: &'static str,
    pub about: &'static str,
    /// Cheat commands are for operators only.
    pub for_operators: bool,
    /// Runs it. A refused command still commits (its reason is the reply), so make every
    /// check before the first write: a command must never write and then return `Err`.
    pub run: fn(&ReducerContext, &[&str]) -> Outcome,
}

const COMMANDS: &[Command] = &[
    Command { name: "help", usage: "", about: "lists the commands you can use", for_operators: false, run: help },
    abilities::GAMEMODE,
    abilities::FLY,
    abilities::GOD,
    abilities::INVISIBLE,
    abilities::SPEED,
    teleport::TP,
    blocks::SETBLOCK,
    creatures::CREATURES,
    operators::OP,
    operators::DEOP,
    weather::WEATHER,
    weather::WIND,
    weather::PRECIPITATION,
    time::TIME,
    map::SEED,
    map::NEWWORLD,
];

/// Runs a command line without its `/`, such as `gamemode creative`.
pub fn run(ctx: &ReducerContext, line: &str) -> Outcome {
    let mut words = line.split_whitespace();
    let name = words.next().unwrap_or_default().to_lowercase();
    let arguments: Vec<&str> = words.collect();
    let command = COMMANDS.iter().find(|command| command.name == name).ok_or_else(|| format!("unknown command /{name}, try /help"))?;
    if command.for_operators && !is_operator(ctx, ctx.sender()) {
        return Err(format!("/{name} is for operators only (cheats)"));
    }
    (command.run)(ctx, &arguments)
}

fn help(ctx: &ReducerContext, _arguments: &[&str]) -> Outcome {
    let operator = is_operator(ctx, ctx.sender());
    let lines: Vec<String> = COMMANDS
        .iter()
        .filter(|command| operator || !command.for_operators)
        .map(|command| match command.usage {
            "" => format!("/{}: {}", command.name, command.about),
            usage => format!("/{} {usage}: {}", command.name, command.about),
        })
        .collect();
    Ok(lines.join("\n"))
}

/// The player named at `index`, or the caller when the argument is left out.
fn target(ctx: &ReducerContext, arguments: &[&str], index: usize) -> Result<Identity, String> {
    arguments.get(index).map_or(Ok(ctx.sender()), |name| player_called(ctx, name))
}

/// The player with this name, ignoring case; `me` is the caller.
fn player_called(ctx: &ReducerContext, name: &str) -> Result<Identity, String> {
    if name.eq_ignore_ascii_case("me") {
        return Ok(ctx.sender());
    }
    find_player(ctx, name).ok_or_else(|| format!("there is no player called {name}"))
}

/// "you" for the caller, their name for anyone else.
fn who(ctx: &ReducerContext, identity: Identity) -> String {
    if identity == ctx.sender() { "you".to_string() } else { name_of(ctx, identity) }
}

fn usage(command: &str, usage: &str) -> String {
    format!("usage: /{command} {usage}")
}

/// For commands open to everyone that change something only operators may: `action` such as "changing the weather".
fn require_operator(ctx: &ReducerContext, action: &str) -> Result<(), String> {
    if is_operator(ctx, ctx.sender()) { Ok(()) } else { Err(format!("{action} is for operators only (cheats)")) }
}

/// The caller's world and position in blocks, or the home world's spawn when
/// they have not reported a location (server tooling).
fn caller_place(ctx: &ReducerContext) -> Result<(u32, f64, f64), String> {
    if let Some(location) = location_of(ctx, ctx.sender()) {
        return Ok((location.world_id, location.x, location.z));
    }
    let home = content().home_world_type().id.as_str();
    let world = ctx.db.world().iter().find(|world| world.world_type == home).ok_or("the home world does not exist yet")?;
    let spawn = ctx.db.world_spawn().world_id().find(world.id);
    Ok(spawn.map_or((world.id, 0.0, 0.0), |spawn| (world.id, spawn.x as f64 + 0.5, spawn.z as f64 + 0.5)))
}

/// A coordinate word: `~` or `~5` counts from `base`. A whole number stands in
/// the middle of its block when `center` (x and z), as in Minecraft. `None` when
/// it is not a finite number.
fn coordinate(word: &str, base: f64, center: bool) -> Option<f64> {
    let value = match word.strip_prefix('~') {
        Some("") => base,
        Some(offset) => base + offset.parse::<f64>().ok()?,
        None => {
            let value: f64 = word.parse().ok()?;
            if center && !word.contains('.') { value + 0.5 } else { value }
        }
    };
    value.is_finite().then_some(value)
}
