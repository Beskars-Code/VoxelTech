//! `/newworld` and `/seed`: the seed a world's map grows from, and trying another map (cheats).

use content::stable_hash;
use spacetimedb::{ReducerContext, Table};

use super::{Command, Outcome, caller_place, usage};
use crate::definitions::content;
use crate::world::{World, replace_map, world};

pub const NEWWORLD: Command = Command {
    name: "newworld",
    usage: "<world> [seed]",
    about: "replaces the home world's map, players' builds too, with the one a seed grows (a number, any word, or \
            a random one when left out); everyone in it goes to the new spawn once the world generator has made it (cheats)",
    for_operators: true,
    run: newworld,
};

pub const SEED: Command = Command { name: "seed", usage: "", about: "tells the seed your world's map grows from", for_operators: false, run: seed };

fn newworld(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let (word, seed) = match arguments {
        [word] => (word, ctx.random()),
        [word, seed] => (word, seed_from(seed)),
        _ => return Err(usage(NEWWORLD.name, NEWWORLD.usage)),
    };
    let world = world_called(ctx, word)?;
    replace_map(ctx, world.id, seed)?;
    Ok(format!("{} has a new map, seed {seed}. Everyone in it waits where they are, then goes to its spawn once the world generator has made it", name_of(&world)))
}

fn seed(ctx: &ReducerContext, _arguments: &[&str]) -> Outcome {
    let (world_id, _, _) = caller_place(ctx)?;
    let world = ctx.db.world().id().find(world_id).ok_or_else(|| format!("there is no world {world_id}"))?;
    Ok(format!("{}'s map grows from seed {}", name_of(&world), world.seed))
}

/// A number is the seed itself; any other word gives the same seed every time.
fn seed_from(word: &str) -> u64 {
    word.parse().unwrap_or_else(|_| stable_hash(word.bytes()))
}

/// The world with this number, type ID (voxeltech:terra) or name (Terra), ignoring case.
fn world_called(ctx: &ReducerContext, word: &str) -> Result<World, String> {
    let matches = |world: &World| world.id.to_string() == word || world.world_type.eq_ignore_ascii_case(word) || name_of(world).eq_ignore_ascii_case(word);
    ctx.db.world().iter().find(matches).ok_or_else(|| {
        let names: Vec<String> = ctx.db.world().iter().map(|world| name_of(&world)).collect();
        format!("there is no world called {word} (try {})", names.join(", "))
    })
}

/// A world's name, from its type: Terra.
fn name_of(world: &World) -> String {
    content().world_type(&world.world_type).map_or_else(|| world.world_type.clone(), |kind| kind.name.clone())
}
