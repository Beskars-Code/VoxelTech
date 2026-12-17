//! Runs the visual effects of `definitions/effects/` as particles: small voxel
//! shapes (a leaf, a chunk of stone, a puff of smoke, or a single voxel) that
//! appear, move, spin, fade and glow. Blocks near the camera play their ambient
//! effects on and on (a torch's flame, leaves falling); `play` runs an effect's
//! bursts once (debris where a block broke, later spells and attacks). The game
//! calls `step` every frame and draws `views`, one batch per shape; the server
//! never runs effects.

mod colors;
mod library;
mod particle;
mod random;

use std::collections::HashMap;
use std::sync::Arc;

use content::{Content, Emitter, Facing, Rgb, SECTION_BLOCKS, Spawn};

pub use colors::block_colors;
use library::Library;
pub use library::Shape;
use particle::Particle;
pub use particle::ParticleView;
use random::Random;

/// The most particles of one shape alive at once; that shape spawns none past
/// it, so one effect (leaves in a forest) never crowds out another (a torch).
const MOST_PER_SHAPE: usize = 1024;
/// Blocks play their ambient effects only within this many blocks of the camera.
const AMBIENT_REACH: f64 = 32.0;

/// One effect of the library, by its place in it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct EffectRef(usize);

/// A block that plays an effect, and what the effect needs to know about it.
#[derive(Clone)]
pub struct Source {
    /// The block's lowest corner, in blocks (y up).
    pub block: [i32; 3],
    /// How it sits there: its effects turn and move with it (a wall torch's flame).
    pub pose: Pose,
    /// Its voxels' colors, for emitters with `"colors": "block"`.
    pub colors: Arc<[Rgb]>,
    /// Whether the block right below it is air.
    pub air_below: bool,
    /// Local source activity, from zero (the unchanged emitter) to one (its response gains).
    pub influence: f32,
}

/// How a placed block sits in its cell: the way it faces, and how far its effects move from where its
/// model has them (a wall torch's tip), in blocks before turning to the facing.
#[derive(Clone, Copy, Debug)]
pub struct Pose {
    pub facing: Facing,
    pub shift: [f32; 3],
}

impl Pose {
    /// A block as its model has it.
    pub const UPRIGHT: Pose = Pose { facing: Facing::Up, shift: [0.0; 3] };

    /// Where a point of the block's model (blocks from its lowest corner) is once the block sits this way.
    fn place(&self, point: [f32; 3]) -> [f32; 3] {
        self.facing.place(point, self.shift)
    }
}

/// Where a particle is born: the lowest corner of its block (blocks, y up) and how the block sits.
#[derive(Clone, Copy)]
pub(crate) struct Spot {
    corner: [f64; 3],
    pose: Pose,
    influence: f32,
}

impl Spot {
    /// A point given in the block's model (blocks from its corner), in the world.
    pub(crate) fn place(&self, point: [f32; 3]) -> [f64; 3] {
        let placed = self.pose.place(point);
        std::array::from_fn(|axis| self.corner[axis] + f64::from(placed[axis]))
    }

    /// A direction given in the block's model, turned the way the block faces.
    pub(crate) fn turn(&self, direction: [f32; 3]) -> [f32; 3] {
        self.pose.facing.turn(direction)
    }
}

/// What `step` needs to know about the world this frame.
pub struct Frame {
    /// The camera, in blocks (y up): ambient effects play near it.
    pub camera: [f64; 3],
    /// The wind at the camera, in blocks per second along x and z.
    pub wind: [f32; 2],
    /// Seconds since the last step.
    pub seconds: f32,
}

/// One ambient emitter of a block, with how far it is to its next particle.
struct Ambient {
    emitter: usize,
    spot: Spot,
    colors: Arc<[Rgb]>,
    /// Particles owed; one spawns each time it passes 1.
    owed: f32,
}

pub struct Effects {
    library: Library,
    /// Ambient emitters by chunk column (x and z, in sections).
    columns: HashMap<[i32; 2], Vec<Ambient>>,
    particles: Vec<Particle>,
    /// Live particles of each shape.
    counts: Vec<usize>,
    random: Random,
}

impl Effects {
    pub fn new(content: &Content, seed: u64) -> Self {
        let library = Library::new(content);
        let counts = vec![0; library.shapes.len()];
        Self { library, columns: HashMap::new(), particles: Vec::new(), counts, random: Random::new(seed) }
    }

    pub fn effect(&self, id: &str) -> Option<EffectRef> {
        self.library.by_id.get(id).copied()
    }

    /// Every shape a particle can take, in the order `ParticleView::shape` counts them.
    pub fn shapes(&self) -> &[Shape] {
        &self.library.shapes
    }

    /// Replaces the ambient effects of a chunk column: what each block in it plays.
    pub fn set_column(&mut self, column: [i32; 2], sources: &[(EffectRef, Source)]) {
        let mut previous: HashMap<_, _> = self.columns.remove(&column).unwrap_or_default().into_iter()
            .map(|source| ((source.emitter, source.spot.corner.map(f64::to_bits)), source.owed)).collect();
        let mut ambient = Vec::new();
        for (effect, source) in sources {
            for emitter in self.library.effects[effect.0].clone() {
                if self.library.emitters[emitter].needs_air_below && !source.air_below {
                    continue;
                }
                let spot = Spot { corner: source.block.map(f64::from), pose: source.pose, influence: source.influence };
                let owed = previous.remove(&(emitter, spot.corner.map(f64::to_bits))).unwrap_or_else(|| self.random.unit());
                ambient.push(Ambient { emitter, spot, colors: source.colors.clone(), owed });
            }
        }
        if !ambient.is_empty() {
            self.columns.insert(column, ambient);
        }
    }

    /// Plays an effect's bursts once in the block whose lowest corner is `block` (blocks, y up).
    /// Steady streams only play from blocks near the camera (`set_column`), so an effect
    /// that plays on and on plays nothing here: false.
    pub fn play(&mut self, effect: EffectRef, block: [f64; 3], colors: &[Rgb]) -> bool {
        self.play_with_influence(effect, block, colors, 0.0)
    }

    /// Plays bursts with this source's bounded activity, without changing the shared effect.
    pub fn play_with_influence(&mut self, effect: EffectRef, block: [f64; 3], colors: &[Rgb], influence: f32) -> bool {
        let mut played = false;
        for emitter in self.library.effects[effect.0].clone() {
            let Spawn::Burst(count) = self.library.emitters[emitter].spawn else { continue };
            played = true;
            let rate = self.library.emitters[emitter].response.scales(influence)[0];
            let count = (count as f32 * rate).ceil().min(MOST_PER_SHAPE as f32) as usize;
            for _ in 0..count {
                self.spawn(emitter, Spot { corner: block, pose: Pose::UPRIGHT, influence }, colors);
            }
        }
        played
    }

    /// Moves every particle a frame on, drops the dead and spawns ambient ones.
    /// `floor_below` gives the height of the ground under a point (blocks), for particles that land.
    pub fn step(&mut self, frame: &Frame, mut floor_below: impl FnMut([f64; 3]) -> f64) {
        let library = &self.library;
        for particle in &mut self.particles {
            let settings = &library.emitters[particle.emitter];
            if let Some(at) = particle.needs_floor(settings) {
                particle.floor = Some(floor_below(at));
            }
            particle.step(settings, library.shapes[particle.shape].model.size(), frame.wind, frame.seconds);
        }
        self.particles.retain(Particle::alive);
        self.counts.fill(0);
        for particle in &self.particles {
            self.counts[particle.shape] += 1;
        }
        self.spawn_ambient(frame);
    }

    /// What to draw this frame.
    pub fn views(&self) -> impl Iterator<Item = ParticleView> + '_ {
        self.particles.iter().map(|particle| particle.view(&self.library.emitters[particle.emitter]))
    }

    fn spawn_ambient(&mut self, frame: &Frame) {
        let room = (MOST_PER_SHAPE * self.counts.len()).saturating_sub(self.particles.len());
        let mut due = Vec::new();
        for (column, ambient) in &mut self.columns {
            if column_distance(*column, frame.camera) <= AMBIENT_REACH {
                owe_particles(ambient, &self.library.emitters, frame.seconds, room, &mut due);
            }
        }
        for (emitter, spot, colors) in due {
            self.spawn(emitter, spot, &colors);
        }
    }

    /// A new particle of one of the emitter's shapes, unless that shape has no room left.
    fn spawn(&mut self, emitter: usize, spot: Spot, colors: &[Rgb]) {
        let shapes = self.library.emitter_shapes[emitter].clone();
        let shape = shapes.start + (self.random.unit() * shapes.len() as f32) as usize;
        if self.counts[shape] >= MOST_PER_SHAPE {
            return;
        }
        self.counts[shape] += 1;
        let settings = &self.library.emitters[emitter];
        self.particles.push(Particle::spawn(emitter, settings, shape, spot, colors, &mut self.random));
    }
}

/// A particle owed: its emitter, where its block is and how it sits, and the block's colors.
type Due = (usize, Spot, Arc<[Rgb]>);

/// Adds to `due` the particles a column's ambient emitters owe after `seconds`, while there is room.
fn owe_particles(ambient: &mut [Ambient], emitters: &[Emitter], seconds: f32, room: usize, due: &mut Vec<Due>) {
    for source in ambient {
        let Spawn::PerSecond(rate) = emitters[source.emitter].spawn else { continue };
        source.owed += rate * emitters[source.emitter].response.scales(source.spot.influence)[0] * seconds;
        let whole = source.owed.floor();
        source.owed -= whole;
        let count = (whole as usize).min(room.saturating_sub(due.len()));
        due.extend(std::iter::repeat_n((source.emitter, source.spot, source.colors.clone()), count));
    }
}

/// How far the camera is from a chunk column, across the ground, in blocks.
fn column_distance(column: [i32; 2], camera: [f64; 3]) -> f64 {
    let side = f64::from(SECTION_BLOCKS);
    let gap = |section: i32, at: f64| {
        let low = f64::from(section) * side;
        (low - at).max(at - (low + side)).max(0.0)
    };
    gap(column[0], camera[0]).hypot(gap(column[1], camera[2]))
}
