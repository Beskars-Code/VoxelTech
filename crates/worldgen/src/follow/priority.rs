//! Coverage and prediction for real terrain, independent of database delivery.

use std::collections::{HashMap, HashSet};
use std::time::{Duration, Instant};

use crate::{columns, server};

pub type Chunk = (i32, i32);
type Rank = (u8, u8, i64);

pub struct Player {
    pub chunk: Chunk,
    position: [f64; 2],
    velocity: [f64; 2],
}

pub struct Sample {
    position: [f64; 2],
    moves: u32,
    changed: Instant,
    velocity: [f64; 2],
}

impl Sample {
    fn observe(&mut self, location: &server::OnlinePlayer, now: Instant) {
        let position = [location.x, location.z];
        if self.moves != location.moves {
            *self = Self { position, moves: location.moves, changed: now, velocity: [0.0; 2] };
            return;
        }
        if self.position == position {
            if now.duration_since(self.changed) > Duration::from_secs(1) { self.velocity = [0.0; 2]; }
            return;
        }
        let seconds = now.duration_since(self.changed).as_secs_f64().max(0.05);
        self.velocity = std::array::from_fn(|axis| ((position[axis] - self.position[axis]) / seconds).clamp(-160.0, 160.0));
        self.position = position;
        self.changed = now;
    }
}

pub fn players(conn: &crate::module_bindings::DbConnection, world_id: u32, samples: &mut HashMap<String, Sample>) -> Vec<Player> {
    let locations = server::online_players(conn, world_id);
    let identities: HashSet<_> = locations.iter().map(|location| location.identity.as_str()).collect();
    samples.retain(|identity, _| identities.contains(identity.as_str()));
    let now = Instant::now();
    locations.into_iter().map(|location| {
        let sample = samples.entry(location.identity.clone()).or_insert(Sample {
            position: [location.x, location.z], moves: location.moves, changed: now, velocity: [0.0; 2],
        });
        sample.observe(&location, now);
        Player { chunk: chunk(sample.position), position: sample.position, velocity: sample.velocity }
    }).collect()
}

fn chunk(position: [f64; 2]) -> Chunk {
    let side = f64::from(content::SECTION_BLOCKS);
    ((position[0] / side).floor() as i32, (position[1] / side).floor() as i32)
}

fn forecasts(player: &Player) -> impl Iterator<Item = Chunk> + '_ {
    [0.75, 1.5, 2.25, 3.0].into_iter().map(|seconds| {
        chunk(std::array::from_fn(|axis| player.position[axis] + player.velocity[axis] * seconds))
    })
}

pub fn tiles(world: &server::PublishedWorld, players: &[Player], radius: i32) -> HashSet<Chunk> {
    let mut tiles = HashSet::new();
    for player in players {
        add_tiles(&mut tiles, columns::area(world, player.chunk, radius));
        for center in forecasts(player) { add_tiles(&mut tiles, columns::area(world, center, radius.min(12))); }
    }
    tiles
}

fn add_tiles(tiles: &mut HashSet<Chunk>, positions: Vec<Chunk>) {
    tiles.extend(positions.into_iter().map(|(x, z)| (x.div_euclid(8), z.div_euclid(8))));
}

pub fn next(world: &server::PublishedWorld, players: &[Player], radius: i32, excluded: &HashSet<Chunk>, available: &HashSet<Chunk>) -> Vec<Chunk> {
    let mut candidates = Vec::new();
    for player in players {
        add_area(&mut candidates, world, player.chunk, radius, (3, 0));
        add_area(&mut candidates, world, player.chunk, radius.min(10), (1, 0));
        add_area(&mut candidates, world, player.chunk, radius.min(2), (0, 0));
        for (step, center) in forecasts(player).enumerate() {
            add_area(&mut candidates, world, center, radius.min(12), (2, step as u8));
        }
    }
    candidates.sort_unstable();
    let mut seen = excluded.clone();
    candidates.into_iter().map(|(_, position)| position)
        .filter(|position| available.contains(&(position.0.div_euclid(8), position.1.div_euclid(8))))
        .filter(|position| seen.insert(*position)).take(columns::BATCH_COLUMNS).collect()
}

fn add_area(candidates: &mut Vec<(Rank, Chunk)>, world: &server::PublishedWorld, center: Chunk, radius: i32, class: (u8, u8)) {
    candidates.extend(columns::area(world, center, radius).into_iter().filter(|position| !world.has_column(*position)).map(|position| {
        let (dx, dz) = (i64::from(position.0 - center.0), i64::from(position.1 - center.1));
        ((class.0, class.1, dx * dx + dz * dz), position)
    }));
}
