//! Effect events: where and when lightning strikes or a tumbleweed sets off.
//! Each effect splits the ground into cells and time into seconds; a roll per
//! cell and second decides whether something may happen there, and a second
//! roll against the local weather decides whether it does. The same seed,
//! window and server rows give the same events on every machine.

use worldgen::generate::random::roll;

use crate::conditions::weight;
use crate::kinds::EffectInfo;
use crate::{Overrides, Place, Utc, WeatherPlan};

const EFFECT: u64 = 7200;
/// Streams per effect: whether a cell may get one, when, where along x and z, whether it does, and its own seed.
const STREAMS_PER_EFFECT: u64 = 8;
/// Cells are about an eighth of the reach wide, within these bounds in blocks.
const SMALLEST_CELL: f64 = 16.0;
const LARGEST_CELL: f64 = 512.0;

/// One effect starting at a place and time.
#[derive(Clone, Copy, Debug)]
pub struct Event {
    /// Index into [`WeatherPlan::effects`].
    pub effect: usize,
    pub x: f64,
    pub z: f64,
    /// UTC seconds when it starts.
    pub time: Utc,
    /// Height of the ground (or the sea's surface) under it, in blocks.
    pub ground: f64,
    /// A random number for the effect's own variety (bolt shape, size).
    pub seed: u64,
    /// How fully its conditions held, from 0 to 1.
    pub strength: f32,
}

/// One effect's search: its cells, how likely each is to get a candidate per second, and the window.
struct Search<'a> {
    plan: &'a WeatherPlan,
    index: usize,
    effect: &'a EffectInfo,
    center: (f64, f64),
    window: (Utc, Utc),
    overrides: &'a Overrides,
    cell: f64,
    /// Candidates per cell per second where every condition fully holds.
    chance: f64,
}

pub(crate) fn events(plan: &WeatherPlan, x: f64, z: f64, from: Utc, to: Utc, overrides: &Overrides) -> Vec<Event> {
    let mut events = Vec::new();
    if to <= from {
        return events;
    }
    for (index, effect) in plan.kinds.effects.iter().enumerate() {
        let cell = (f64::from(effect.reach) / 8.0).clamp(SMALLEST_CELL, LARGEST_CELL);
        let chance = f64::from(effect.per_minute) / 60.0 * (cell / 1000.0) * (cell / 1000.0);
        let search = Search { plan, index, effect, center: (x, z), window: (from, to), overrides, cell, chance };
        search.collect(&mut events);
    }
    events.sort_by(|a, b| a.time.total_cmp(&b.time));
    events
}

impl Search<'_> {
    fn collect(&self, events: &mut Vec<Event>) {
        if self.chance <= 0.0 {
            return;
        }
        let reach = f64::from(self.effect.reach);
        let cells = |center: f64| ((center - reach) / self.cell).floor() as i64..=((center + reach) / self.cell).floor() as i64;
        for second in self.window.0.floor() as i64..=self.window.1.floor() as i64 {
            for cell_x in cells(self.center.0) {
                events.extend(cells(self.center.1).filter_map(|cell_z| self.cell_event(cell_x, cell_z, second)));
            }
        }
    }

    /// The event one cell gets in one second, if any.
    fn cell_event(&self, cell_x: i64, cell_z: i64, second: i64) -> Option<Event> {
        let stream = EFFECT + self.index as u64 * STREAMS_PER_EFFECT;
        let rolled = |offset: u64| roll(self.plan.seed, stream + offset, cell_x, cell_z, second);
        if rolled(0) >= self.chance {
            return None;
        }
        let time = second as f64 + rolled(1);
        let (x, z) = ((cell_x as f64 + rolled(2)) * self.cell, (cell_z as f64 + rolled(3)) * self.cell);
        let (dx, dz) = (x - self.center.0, z - self.center.1);
        let reach = f64::from(self.effect.reach);
        if time < self.window.0 || time >= self.window.1 || dx * dx + dz * dz > reach * reach {
            return None;
        }
        let place = self.plan.place(x, z);
        let strength = strength(self.plan, self.effect, &place, (x, z), time, self.overrides);
        if rolled(4) as f32 >= strength {
            return None;
        }
        let seed = (rolled(5) * (1u64 << 53) as f64) as u64;
        let ground = self.plan.sea_level + f64::from(place.elevation.max(0.0));
        Some(Event { effect: self.index, x, z, time, ground, seed, strength })
    }
}

/// How fully the effect's conditions hold: its own ranges times how much of the weather it needs is present.
fn strength(plan: &WeatherPlan, effect: &EffectInfo, place: &Place, (x, z): (f64, f64), time: Utc, overrides: &Overrides) -> f32 {
    let here = plan.here(place, x, z, time, overrides);
    let conditions = weight(&effect.when, &here.local);
    if effect.during.is_empty() || conditions <= 0.0 {
        return conditions;
    }
    let shares = plan.kinds.shares(&here.local, here.forced);
    conditions * effect.during.iter().map(|&kind| shares[kind]).sum::<f32>()
}
