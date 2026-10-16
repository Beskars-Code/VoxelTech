//! `/time`. Anyone may ask the time and the moon's phase; moving the clock is for operators
//! (cheats). The clock only jumps forward, so the moon keeps going through its phases in order.

use ::sky::{PHASES, SkyPlan, Utc, phase_of};
use content::WorldSky;
use spacetimedb::ReducerContext;

use super::{Command, Outcome, caller_place, require_operator, usage};
use crate::sky::{advance_clock, clock_offset, sky_of, utc};

pub const TIME: Command = Command {
    name: "time",
    usage: "[set <sunrise|noon|sunset|midnight|hh:mm> | moon <new|first|full|last>]",
    about: "tells the time and the moon's phase; set jumps forward to that time, moon to the next time that moon is best seen, everywhere (cheats)",
    for_operators: false,
    run: time,
};

/// What `require_operator` says operators alone may do here.
const CHANGING: &str = "changing the time";
const MINUTES_PER_DAY: f64 = 24.0 * 60.0;

/// The clock for the caller's world right now.
struct Clock {
    world_id: u32,
    sky: &'static WorldSky,
    plan: SkyPlan,
    now: Utc,
    offset: f64,
}

fn time(ctx: &ReducerContext, arguments: &[&str]) -> Outcome {
    let (world_id, _, _) = caller_place(ctx)?;
    let sky = sky_of(ctx, world_id)?;
    let clock = Clock { world_id, sky, plan: SkyPlan::new(sky), now: utc(ctx.timestamp), offset: clock_offset(ctx, world_id) };
    let Some(word) = arguments.first() else { return Ok(describe(&clock, 0.0)) };
    require_operator(ctx, CHANGING)?;
    let seconds = match (word.to_lowercase().as_str(), arguments.get(1)) {
        ("set", Some(when)) => seconds_until_time(&clock, when)?,
        ("moon", Some(phase)) => seconds_until_moon(&clock, phase)?,
        _ => return Err(usage(TIME.name, TIME.usage)),
    };
    if seconds <= 0.0 {
        return Ok(format!("Already there. {}", describe(&clock, 0.0)));
    }
    advance_clock(ctx, clock.world_id, seconds);
    let hours = seconds / clock.plan.day_seconds() * 24.0;
    Ok(format!("The clock jumped {hours:.1} hours forward everywhere. {}", describe(&clock, seconds)))
}

/// Seconds to the next time the clock shows `when`: a word or `hh:mm`.
fn seconds_until_time(clock: &Clock, when: &str) -> Result<f64, String> {
    let time = match when.to_lowercase().as_str() {
        "sunrise" => clock.plan.sunrise(),
        "noon" => 0.5,
        "sunset" => clock.plan.sunset(),
        "midnight" => 0.0,
        other => parse_clock(other).ok_or_else(|| usage(TIME.name, TIME.usage))?,
    };
    Ok(clock.plan.until(clock.now, clock.offset, time))
}

/// Seconds to the next moment the first moon is best seen in a phase (`SkyPlan::until_phase`).
fn seconds_until_moon(clock: &Clock, phase: &str) -> Result<f64, String> {
    let index = match phase.to_lowercase().as_str() {
        "new" => 0,
        "first" => 2,
        "full" => 4,
        "last" => 6,
        _ => return Err(usage(TIME.name, TIME.usage)),
    };
    let moon = clock.sky.moons.first().ok_or("this world has no moon")?;
    clock.plan.until_phase(0, clock.now, clock.offset, index).ok_or_else(|| format!("{} is never {} at midnight", moon.name, PHASES[index]))
}

/// `hh:mm` on a 24-hour clock, as a share of the day since midnight.
fn parse_clock(text: &str) -> Option<f64> {
    let (hours, minutes) = text.split_once(':')?;
    let (hours, minutes): (u32, u32) = (hours.parse().ok()?, minutes.parse().ok()?);
    (hours < 24 && minutes < 60).then(|| f64::from(hours * 60 + minutes) / MINUTES_PER_DAY)
}

/// The time and every moon's phase, `ahead` seconds after the clock's current offset.
fn describe(clock: &Clock, ahead: f64) -> String {
    let offset = clock.offset + ahead;
    let now = clock.plan.now(clock.now, offset);
    let part = if (clock.plan.sunrise()..clock.plan.sunset()).contains(&now.time) { "day" } else { "night" };
    let mut text = format!("It is {} ({part}).", clock_text(now.time));
    for (index, moon) in clock.sky.moons.iter().enumerate() {
        let state = clock.plan.moon(index, clock.now, offset);
        text.push_str(&format!(" {} is {} ({:.0}% lit).", moon.name, PHASES[phase_of(state.age)], state.lit * 100.0));
    }
    text.push_str(&format!(
        " Sunrise {}, sunset {}; a day lasts {:.0} minutes.",
        clock_text(clock.plan.sunrise()),
        clock_text(clock.plan.sunset()),
        clock.sky.day_minutes
    ));
    text
}

/// A share of the day as `hh:mm`.
fn clock_text(time: f64) -> String {
    let minutes = (time * MINUTES_PER_DAY).floor() as u32 % MINUTES_PER_DAY as u32;
    format!("{:02}:{:02}", minutes / 60, minutes % 60)
}
