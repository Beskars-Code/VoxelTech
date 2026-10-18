//! `/gamemode`, `/fly`, `/god`, `/invisible` and `/speed`.

use spacetimedb::ReducerContext;

use super::{Command, Outcome, target, usage, who};
use crate::players::{GameMode, MOST_SPEED, NORMAL_SPEED, PlayerAbilities, abilities_of, save_abilities};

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

pub const SPEED: Command = Command {
    name: "speed",
    usage: "<1-10> [player]",
    about: "multiplies walking, running and flying speed; 1 is normal",
    for_operators: true,
    run: speed,
};

fn gamemode(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let mode = match arguments.first().map(|word| word.to_lowercase()).as_deref() {
        Some("creative" | "c" | "1") => GameMode::Creative,
        Some("survival" | "s" | "0") => GameMode::Survival,
        _ => return Err(usage(GAMEMODE.name, GAMEMODE.usage)),
    };
    let player = target(ctx, arguments, 1)?;
    let speed = abilities_of(ctx, player).speed;
    save_abilities(ctx, PlayerAbilities { speed, ..PlayerAbilities::of_mode(player, mode) })?;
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

fn speed(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let speed = match arguments.first().and_then(|word| word.parse::<u8>().ok()) {
        Some(speed) if (NORMAL_SPEED..=MOST_SPEED).contains(&speed) => speed,
        _ => return Err(format!("speed is a whole number from {NORMAL_SPEED} (normal) to {MOST_SPEED}; {}", usage(SPEED.name, SPEED.usage))),
    };
    let player = target(ctx, arguments, 1)?;
    save_abilities(ctx, PlayerAbilities { speed, ..abilities_of(ctx, player) })?;
    Ok(format!("speed is now {speed} for {}", who(ctx, player)))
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
