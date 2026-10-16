//! `/gamemode`, `/fly`, `/god` and `/invisible`.

use spacetimedb::ReducerContext;

use super::{Command, Outcome, target, usage, who};
use crate::players::{GameMode, PlayerAbilities, abilities_of, save_abilities};

pub const GAMEMODE: Command = Command {
    name: "gamemode",
    usage: "<creative|survival> [player]",
    about: "creative turns flying, god mode and invisibility on; survival turns them off",
    for_operators: true,
    run: gamemode,
};

pub const FLY: Command = Command { name: "fly", usage: "[player]", about: "turns flying on or off", for_operators: true, run: fly };

pub const GOD: Command = Command { name: "god", usage: "[player]", about: "turns god mode (no damage) on or off", for_operators: true, run: god };

pub const INVISIBLE: Command =
    Command { name: "invisible", usage: "[player]", about: "turns being unseen by creatures on or off", for_operators: true, run: invisible };

fn gamemode(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let mode = match arguments.first().map(|word| word.to_lowercase()).as_deref() {
        Some("creative" | "c" | "1") => GameMode::Creative,
        Some("survival" | "s" | "0") => GameMode::Survival,
        _ => return Err(usage(GAMEMODE.name, GAMEMODE.usage)),
    };
    let player = target(ctx, arguments, 1)?;
    save_abilities(ctx, PlayerAbilities::of_mode(player, mode))?;
    Ok(format!("{} now in {} mode", sentence_start(&who(ctx, player), "are", "is"), format!("{mode:?}").to_lowercase()))
}

fn fly(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    toggle(ctx, arguments, "flying", |abilities| &mut abilities.can_fly)
}

fn god(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    toggle(ctx, arguments, "god mode", |abilities| &mut abilities.god)
}

fn invisible(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    toggle(ctx, arguments, "invisibility", |abilities| &mut abilities.invisible)
}

/// Flips one ability of the player named first (or the caller).
fn toggle(ctx: &ReducerContext, arguments: &[&str], what: &str, ability: fn(&mut PlayerAbilities) -> &mut bool) -> Outcome {
    let player = target(ctx, arguments, 0)?;
    let mut abilities = abilities_of(ctx, player);
    let flag = ability(&mut abilities);
    *flag = !*flag;
    let state = if *flag { "on" } else { "off" };
    save_abilities(ctx, abilities)?;
    Ok(format!("{what} is now {state} for {}", who(ctx, player)))
}

/// "You are" or "Alex is".
fn sentence_start(who: &str, plural: &str, singular: &str) -> String {
    if who == "you" { format!("You {plural}") } else { format!("{who} {singular}") }
}
