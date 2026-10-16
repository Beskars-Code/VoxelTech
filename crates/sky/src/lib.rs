//! Day and night: the time of day and where a world's sun and moons stand at any moment, from
//! the world's `sky` section, the UTC time and the server's clock offset (`world_clock`, which
//! `/time` moves forward). A pure function of those, so every player sees the same sky and the
//! server's `/time` agrees with the game.
//!
//! A moon stands where its phase puts it, as the real moon does: it trails the sun by its age
//! (a full turn per cycle), so a full moon is up all night, a half moon half the night, a
//! crescent only near dusk or dawn, and a new moon crosses the sky with the sun.

mod path;

use std::f64::consts::TAU;

use content::WorldSky;
use path::SunPath;

/// Seconds since the Unix epoch.
pub type Utc = f64;

/// A moon's phases from new, in the order it goes through them. A night is named after its
/// moon's phase at midnight.
pub const PHASES: [&str; 8] =
    ["new", "waxing crescent", "first quarter", "waxing gibbous", "full", "waning gibbous", "last quarter", "waning crescent"];

/// A moment passed less than this long ago (a share of the day: 5 minutes on its clock) still
/// counts as now, so the same `/time` sent twice does not jump a whole day or cycle.
const JUST_PASSED: f64 = 5.0 / (24.0 * 60.0);
/// How long after sunset (or before sunrise) a waxing (or waning) moon is best seen: an hour on the clock.
const AFTER_DUSK: f64 = 1.0 / 24.0;

/// A world's day and night, ready to answer for any moment.
pub struct SkyPlan {
    day_seconds: f64,
    daylight: f64,
    sun: SunPath,
    moons: Vec<MoonPlan>,
}

struct MoonPlan {
    cycle_days: f64,
    size: f64,
}

/// The sky at one moment.
#[derive(Clone, Copy, Debug)]
pub struct SkyNow {
    /// Days since the clock started (the Unix epoch, plus the server's offset).
    pub day: i64,
    /// Share of the day since midnight, from 0 to 1 (0.5 is noon).
    pub time: f64,
    /// Radians the sky has turned about its pole since noon; the stars turn with it.
    pub turn: f64,
    /// Unit direction toward the sun, in world axes: x east, y up, z south.
    pub sun: [f64; 3],
}

/// One moon at one moment.
#[derive(Clone, Copy, Debug)]
pub struct MoonNow {
    /// Unit direction toward it, in world axes: x east, y up, z south.
    pub direction: [f64; 3],
    /// Share of its cycle since new moon, from 0 to 1 (0.5 is full).
    pub age: f64,
    /// Share of its face the sun lights, from 0 to 1.
    pub lit: f64,
}

impl SkyPlan {
    pub fn new(sky: &WorldSky) -> Self {
        Self {
            day_seconds: sky.day_minutes * 60.0,
            daylight: sky.daylight,
            sun: SunPath::new(sky.daylight, sky.noon_height),
            moons: sky.moons.iter().map(|moon| MoonPlan { cycle_days: moon.cycle_days, size: moon.size }).collect(),
        }
    }

    pub fn day_seconds(&self) -> f64 {
        self.day_seconds
    }

    /// When the sun rises and sets, as shares of the day since midnight.
    pub fn sunrise(&self) -> f64 {
        0.5 - self.daylight / 2.0
    }

    pub fn sunset(&self) -> f64 {
        0.5 + self.daylight / 2.0
    }

    pub fn moon_count(&self) -> usize {
        self.moons.len()
    }

    /// How wide a moon looks, in degrees.
    pub fn moon_size(&self, moon: usize) -> f64 {
        self.moons[moon].size
    }

    pub fn now(&self, utc: Utc, offset: f64) -> SkyNow {
        let days = self.days(utc, offset);
        let day = days.floor();
        let time = days - day;
        SkyNow { day: day as i64, time, turn: hour(time), sun: self.sun.direction(hour(time), self.sun.height()) }
    }

    /// The axis the sky turns about, in world axes: x east, y up, z south.
    pub fn pole(&self) -> [f64; 3] {
        self.sun.pole()
    }

    pub fn moon(&self, moon: usize, utc: Utc, offset: f64) -> MoonNow {
        let days = self.days(utc, offset);
        let age = moon_age(days, self.moons[moon].cycle_days);
        let turn = TAU * age;
        // Trailing the sun by its age, on the far side of the sky's equator when full.
        let direction = self.sun.direction(hour(days.rem_euclid(1.0)) - turn, self.sun.height() * turn.cos());
        MoonNow { direction, age, lit: (1.0 - turn.cos()) / 2.0 }
    }

    /// Seconds from now to the next moment the clock shows `time` (a share of the day since
    /// midnight). 0 if it shows it now or did a moment ago, so asking twice never skips a day.
    pub fn until(&self, utc: Utc, offset: f64, time: f64) -> f64 {
        let ahead = (time - self.now(utc, offset).time).rem_euclid(1.0);
        if ahead > 1.0 - JUST_PASSED { 0.0 } else { ahead * self.day_seconds }
    }

    /// Seconds from now to the next moment a moon is best seen in `phase` (an index into
    /// `PHASES`): its night's midnight when new or full, the evening before while it waxes, the
    /// morning after while it wanes. 0 if that is now or a moment ago. `None` when no night
    /// within a cycle shows that phase, as for a moon whose cycle is shorter than 8 days.
    pub fn until_phase(&self, moon: usize, utc: Utc, offset: f64, phase: usize) -> Option<f64> {
        let now = self.days(utc, offset);
        let cycle = self.moons[moon].cycle_days;
        let first = now.floor() as i64;
        (first..=first + cycle.ceil() as i64 + 1)
            .filter(|&night| phase_of(moon_age(night as f64, cycle)) == phase)
            .map(|night| night as f64 + self.best_seen(phase))
            // Still that phase when best seen, as a moon on another cycle may have moved on by the evening.
            .filter(|&moment| phase_of(moon_age(moment, cycle)) == phase)
            .find(|&moment| moment >= now - JUST_PASSED)
            .map(|moment| (moment - now).max(0.0) * self.day_seconds)
    }

    /// When in its night a moon in `phase` is best seen, in days from that night's midnight.
    fn best_seen(&self, phase: usize) -> f64 {
        match phase {
            1..=3 => self.sunset() - 1.0 + AFTER_DUSK,
            5..=7 => self.sunrise() - AFTER_DUSK,
            _ => 0.0,
        }
    }

    fn days(&self, utc: Utc, offset: f64) -> f64 {
        (utc + offset) / self.day_seconds
    }
}

/// The nearest of the 8 phases to a moon's age: an index into `PHASES`.
pub fn phase_of(age: f64) -> usize {
    (age * PHASES.len() as f64).round() as usize % PHASES.len()
}

fn moon_age(days: f64, cycle_days: f64) -> f64 {
    (days / cycle_days).rem_euclid(1.0)
}

/// Radians the sky has turned since noon.
fn hour(time: f64) -> f64 {
    TAU * (time - 0.5)
}
