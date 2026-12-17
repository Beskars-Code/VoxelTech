//! One particle: where it is, how it moves, and how it looks at its age.

use std::f32::consts::TAU;

use content::{Emitter, EmitterColors, Rgb, VOXELS_PER_SIDE};

use crate::Spot;
use crate::random::Random;

/// Fluttering particles swing this many times per second.
const FLUTTER_PER_SECOND: f32 = 0.6;
/// A block's colors when it gave none.
const GREY: Rgb = [128, 128, 128];
/// The tint that keeps a shape's own colors.
const WHITE: Rgb = [255, 255, 255];
/// A block voxel's side, in blocks.
const VOXEL: f32 = 1.0 / VOXELS_PER_SIDE as f32;

/// What the game draws for one particle this frame.
#[derive(Clone, Copy, Debug)]
pub struct ParticleView {
    /// Its middle, in blocks (y up).
    pub center: [f64; 3],
    /// Which shape it is (`Effects::shapes`).
    pub shape: usize,
    /// How big each voxel of its shape is, in block voxels.
    pub scale: f32,
    /// How it is turned, as a unit quaternion `[x, y, z, w]`.
    pub rotation: [f32; 4],
    /// The color its shape's colors are multiplied by (white keeps them).
    pub color: Rgb,
    /// 0 (gone) to 1.
    pub opacity: f32,
    pub glow: f32,
}

pub(crate) struct Particle {
    /// Index of its emitter among every effect's emitters.
    pub(crate) emitter: usize,
    /// Index of its shape among every effect's shapes.
    pub(crate) shape: usize,
    position: [f64; 3],
    velocity: [f32; 3],
    age: f32,
    life: f32,
    size_gain: f32,
    color: Rgb,
    spin_axis: [f32; 3],
    /// Radians per second.
    spin: f32,
    angle: f32,
    flutter_phase: f32,
    flutter_direction: [f32; 2],
    /// The height its bottom stops at, once known. `None` until the game said
    /// where the ground is; never set for particles that do not land.
    pub(crate) floor: Option<f64>,
    /// The ground height it rests on once it has landed.
    resting_on: Option<f64>,
}

impl Particle {
    /// A new particle of `shape` from `emitter`, somewhere in its box inside the block at `spot`, turned and moved with it.
    pub(crate) fn spawn(emitter: usize, settings: &Emitter, shape: usize, spot: Spot, colors: &[Rgb], random: &mut Random) -> Self {
        let position = spot.place(std::array::from_fn(|axis| random.between(settings.from[axis], settings.to[axis])));
        let [slowest, fastest] = settings.velocity;
        let [_, size_gain, velocity_gain] = settings.response.scales(spot.influence);
        let velocity = spot.turn(std::array::from_fn(|axis| random.between(slowest[axis], fastest[axis]) * velocity_gain));
        let color = pick_color(&settings.colors, colors, random);
        let turn = random.between(0.0, TAU);
        Self {
            emitter,
            shape,
            position,
            velocity,
            age: 0.0,
            life: random.between(settings.lifetime[0], settings.lifetime[1]),
            size_gain,
            color,
            spin_axis: random_axis(random),
            spin: random.between(-settings.spin, settings.spin).to_radians(),
            // Particles that never tumble stand upright (a flame tongue); the others start at any turn.
            angle: if settings.spin > 0.0 { random.between(0.0, TAU) } else { 0.0 },
            flutter_phase: random.between(0.0, TAU),
            flutter_direction: [turn.cos(), turn.sin()],
            floor: None,
            resting_on: None,
        }
    }

    pub(crate) fn alive(&self) -> bool {
        self.age < self.life
    }

    /// Where the game should look for the ground below it, when it lands and has not asked yet.
    pub(crate) fn needs_floor(&self, settings: &Emitter) -> Option<[f64; 3]> {
        (settings.lands && self.floor.is_none()).then_some(self.position)
    }

    /// Moves it `seconds` on, through `wind` (blocks per second along x and z).
    /// `extent` is its shape's size in voxels.
    pub(crate) fn step(&mut self, settings: &Emitter, extent: [usize; 3], wind: [f32; 2], seconds: f32) {
        self.age += seconds;
        if let Some(floor) = self.resting_on {
            // It keeps resting on the ground as its size changes.
            self.position[1] = floor + f64::from(self.half(settings, extent)[1]);
            return;
        }
        self.velocity[1] -= settings.gravity * seconds;
        // Drag pulls its speed toward the air's, so it drifts with the wind.
        let air = [wind[0] * settings.wind, 0.0, wind[1] * settings.wind];
        let pull = (settings.drag * seconds).min(1.0);
        let sway = self.sway_speed(settings);
        for axis in 0..3 {
            self.velocity[axis] -= (self.velocity[axis] - air[axis]) * pull;
            self.position[axis] += f64::from((self.velocity[axis] + sway[axis]) * seconds);
        }
        self.angle += self.spin * seconds;
        self.land(settings, extent);
    }

    pub(crate) fn view(&self, settings: &Emitter) -> ParticleView {
        let fade = if settings.fade > 0.0 { ((self.life - self.age) / settings.fade).clamp(0.0, 1.0) } else { 1.0 };
        let color = settings.fade_to.map_or(self.color, |to| mix(self.color, to, self.progress()));
        let (sine, cosine) = (self.angle / 2.0).sin_cos();
        let [x, y, z] = self.spin_axis;
        ParticleView {
            center: self.position,
            shape: self.shape,
            scale: self.scale(settings),
            rotation: [x * sine, y * sine, z * sine, cosine],
            color,
            opacity: settings.opacity * fade,
            glow: settings.glow,
        }
    }

    /// Side to side speed of a fluttering particle (a leaf swinging as it falls).
    fn sway_speed(&self, settings: &Emitter) -> [f32; 3] {
        let swing = TAU * FLUTTER_PER_SECOND;
        let speed = settings.flutter * swing * (swing * self.age + self.flutter_phase).cos();
        [self.flutter_direction[0] * speed, 0.0, self.flutter_direction[1] * speed]
    }

    /// Stops it once its lowest corner reaches the ground, then lays it flat there,
    /// turned about the vertical only (a leaf lies on the ground, it does not stand on its edge).
    fn land(&mut self, settings: &Emitter, extent: [usize; 3]) {
        let Some(floor) = self.floor else { return };
        let half = self.half(settings, extent);
        if self.position[1] - f64::from(self.lowest_reach(half)) > floor {
            return;
        }
        self.spin_axis = [0.0, 1.0, 0.0];
        self.position[1] = floor + f64::from(half[1]);
        self.velocity = [0.0; 3];
        self.resting_on = Some(floor);
    }

    /// Half its shape's size on each of its own axes now, in blocks.
    fn half(&self, settings: &Emitter, extent: [usize; 3]) -> [f32; 3] {
        extent.map(|voxels| voxels as f32 * self.scale(settings) * VOXEL / 2.0)
    }

    /// How far below its middle its turned shape reaches, for half sizes `half` (blocks).
    fn lowest_reach(&self, half: [f32; 3]) -> f32 {
        let [x, y, z] = self.spin_axis;
        let (sine, cosine) = self.angle.sin_cos();
        let rest = 1.0 - cosine;
        // The vertical row of its rotation matrix: how much each of its own axes points up.
        let up = [sine * z + rest * y * x, cosine + rest * y * y, -sine * x + rest * y * z];
        (0..3).map(|axis| up[axis].abs() * half[axis]).sum()
    }

    /// How big each voxel of its shape is now, in block voxels.
    fn scale(&self, settings: &Emitter) -> f32 {
        let [birth, death] = settings.size;
        (birth + (death - birth) * self.progress()) * self.size_gain
    }

    /// 0 at birth, 1 at death.
    fn progress(&self) -> f32 {
        (self.age / self.life).clamp(0.0, 1.0)
    }
}

/// The particle's tint: one of the emitter's colors, one of the block's, or white to keep the shape's own.
fn pick_color(emitter: &EmitterColors, block: &[Rgb], random: &mut Random) -> Rgb {
    match emitter {
        EmitterColors::Fixed(fixed) => random.pick(fixed),
        EmitterColors::Block if block.is_empty() => GREY,
        EmitterColors::Block => random.pick(block),
        EmitterColors::Own => WHITE,
    }
}

fn mix(from: Rgb, to: Rgb, amount: f32) -> Rgb {
    std::array::from_fn(|channel| {
        let (from, to) = (f32::from(from[channel]), f32::from(to[channel]));
        (from + (to - from) * amount).round() as u8
    })
}

/// A direction picked evenly over the sphere.
fn random_axis(random: &mut Random) -> [f32; 3] {
    let height = random.between(-1.0, 1.0);
    let turn = random.between(0.0, TAU);
    let around = (1.0 - height * height).sqrt();
    [around * turn.cos(), height, around * turn.sin()]
}
