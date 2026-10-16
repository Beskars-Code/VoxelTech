//! The moving parts of the weather: storm systems drifting with the
//! prevailing wind, calm and windy spells, and the wind's direction.

use content::WorldWeather;
use worldgen::generate::noise::fractal_3d;
use worldgen::generate::random::roll;

use crate::Utc;

const STORM: u64 = 7000;
const SPELL: u64 = 7010;
const TURN_X: u64 = 7020;
const TURN_Z: u64 = 7030;
const PREVAILING: u64 = 7040;
const STORM_SPREAD: u64 = 7050;

/// Points sampled to learn how storm noise values spread, so a precipitation
/// value of 30 rains about 30% of the time.
const SPREAD_SAMPLES: i64 = 4096;
/// Rough width in blocks of calm and windy spells, and of turns in the wind's direction.
const SPELL_SIZE: f64 = 30000.0;
const TURN_SIZE: f64 = 8000.0;
/// Rough seconds the wind's direction takes to turn.
const TURN_SECONDS: f64 = 10800.0;
/// How far the wind's direction strays from the prevailing wind.
const TURN_STRENGTH: f64 = 0.9;
/// Below this, storm depth stops growing: places this far from rain are all "far from any storm".
const DRIEST_STORM: f32 = -2.0;
/// Smallest share of rainy time used to scale storm depth, so dry places do not jump.
const LEAST_SHARE: f32 = 0.04;

pub(crate) struct Fields {
    seed: u64,
    storm_size: f64,
    /// Storm drift in blocks per second along x and z.
    drift: [f64; 2],
    change_seconds: f64,
    spell_seconds: f64,
    prevailing: [f64; 2],
    /// Sorted storm noise values from many places and times.
    spread: Vec<f64>,
}

impl Fields {
    pub fn new(settings: &WorldWeather, seed: u64) -> Self {
        let prevailing = prevailing(seed);
        let speed = f64::from(settings.storms.speed);
        let mut fields = Self {
            seed,
            storm_size: f64::from(settings.storms.size),
            drift: [prevailing[0] * speed, prevailing[1] * speed],
            change_seconds: f64::from(settings.storms.change_minutes) * 60.0,
            spell_seconds: f64::from(settings.wind.spell_hours) * 3600.0,
            prevailing,
            spread: Vec::new(),
        };
        fields.spread = (0..SPREAD_SAMPLES)
            .map(|index| {
                let at = |axis: i64, range: f64| (roll(seed, STORM_SPREAD, index, axis, 0) - 0.5) * range;
                fields.raw_storm(at(0, 2.0e6), at(1, 2.0e6), 1.0e9 + at(2, 1.0e8))
            })
            .collect();
        fields.spread.sort_by(f64::total_cmp);
        fields
    }

    /// How deep inside a storm `(x, z)` is at `time`, for a place where it rains
    /// a `share` (0 to 1) of the time: 0 where rain starts, 1 in the core,
    /// down to -2 far from rain.
    pub fn storm(&self, x: f64, z: f64, time: Utc, share: f32) -> f32 {
        let level = self.level(self.raw_storm(x, z, time));
        ((level - (1.0 - share)) / share.max(LEAST_SHARE)).clamp(DRIEST_STORM, 1.0)
    }

    /// Factor for calm (below 1) and windy (above 1) spells.
    pub fn spell(&self, x: f64, z: f64, time: Utc) -> f32 {
        let swing = fractal_3d(self.seed, SPELL, x / SPELL_SIZE, z / SPELL_SIZE, time / self.spell_seconds, 2);
        (1.0 + 1.1 * swing).clamp(0.35, 1.65) as f32
    }

    /// The wind's direction as a unit vector along x and z: the prevailing wind, turned by place and time.
    pub fn direction(&self, x: f64, z: f64, time: Utc) -> [f32; 2] {
        let turn = |stream: u64| TURN_STRENGTH * fractal_3d(self.seed, stream, x / TURN_SIZE, z / TURN_SIZE, time / TURN_SECONDS, 2);
        let (dx, dz) = (self.prevailing[0] + turn(TURN_X), self.prevailing[1] + turn(TURN_Z));
        let length = (dx * dx + dz * dz).sqrt();
        if length < 1e-6 {
            return [self.prevailing[0] as f32, self.prevailing[1] as f32];
        }
        [(dx / length) as f32, (dz / length) as f32]
    }

    /// Storm noise drifting with the prevailing wind and slowly changing shape.
    fn raw_storm(&self, x: f64, z: f64, time: Utc) -> f64 {
        let (sx, sz) = ((x - self.drift[0] * time) / self.storm_size, (z - self.drift[1] * time) / self.storm_size);
        fractal_3d(self.seed, STORM, sx, sz, time / self.change_seconds, 3)
    }

    /// Where a storm noise value ranks among all values, from 0 to 1.
    fn level(&self, value: f64) -> f32 {
        let rank = self.spread.partition_point(|&sample| sample < value);
        if rank == 0 || rank == self.spread.len() {
            return (rank as f64 / self.spread.len() as f64) as f32;
        }
        let (below, above) = (self.spread[rank - 1], self.spread[rank]);
        let within = if above > below { (value - below) / (above - below) } else { 0.5 };
        ((rank as f64 - 1.0 + within + 0.5) / self.spread.len() as f64).clamp(0.0, 1.0) as f32
    }
}

/// The world's prevailing wind direction, picked from the seed.
fn prevailing(seed: u64) -> [f64; 2] {
    for attempt in 0..64 {
        let (dx, dz) = (2.0 * roll(seed, PREVAILING, attempt, 0, 0) - 1.0, 2.0 * roll(seed, PREVAILING, attempt, 1, 0) - 1.0);
        let length = (dx * dx + dz * dz).sqrt();
        if (0.2..=1.0).contains(&length) {
            return [dx / length, dz / length];
        }
    }
    [1.0, 0.0]
}
