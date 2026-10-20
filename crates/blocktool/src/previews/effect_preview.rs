//! Effect previews: a strip of frames of an effect playing, seen from the side
//! (x to the right, y up), so an effect can be tuned without starting the game.
//! It plays from a block that uses it: on and on from one (or, for sparse
//! effects such as falling leaves, a square of them, like a tree's underside)
//! after a warm-up, or once from a block that just broke. An effect no block
//! plays (an item's or a spell's) plays from a bare spot, in grey where it takes
//! the block's colors. A light wind blows to the right.

use std::path::Path;
use std::sync::Arc;

use content::{Content, Effect, Rgb, Spawn, VOXELS_PER_SIDE, Variant, VoxelModel};
use effects::{Effects, Frame, ParticleView, Pose, Shape, Source};

use super::write_rgb_png;

const FRAMES: usize = 8;
const PIXELS_PER_BLOCK: f64 = 160.0;
const GAP_PIXELS: usize = 16;
/// A dusky sky, so both dark smoke and glowing sparks stand out.
const BACKGROUND: Rgb = [92, 108, 128];
const GROUND: Rgb = [62, 54, 46];
const WIND: [f32; 2] = [1.0, 0.0];
const STEP_SECONDS: f32 = 1.0 / 60.0;
/// Looping effects play this long before the first frame, so their streams have filled.
const WARM_UP_SECONDS: f32 = 30.0;
/// Sparse effects play from enough blocks to spawn about this many particles per second, up to a square of 5 by 5.
const PREVIEW_RATE: f32 = 4.0;
const WIDEST_SQUARE: i32 = 5;
/// Blocks dropping particles from below (leaves) hang this high above the ground.
const HANG_BLOCKS: i32 = 4;

/// What one preview shows: where the blocks are and how far the frames reach.
struct Scene {
    /// The block playing it, if one does.
    model: Option<VoxelModel>,
    blocks: Vec<[i32; 3]>,
    /// Whether to draw the blocks (a broken block is gone).
    show_blocks: bool,
    left: f64,
    right: f64,
    top: f64,
}

pub fn write_effect_png(content: &Content, effect: &Effect, path: &Path) -> Result<(), String> {
    let scene = scene(content, effect);
    let mut effects = Effects::new(content, 7);
    let reference = effects.effect(effect.id.as_str()).expect("the effect came from this content");
    let colors: Arc<[Rgb]> = scene.model.as_ref().map_or_else(Vec::new, effects::block_colors).into();
    let (first, between) = start(&mut effects, reference, effect, &scene, &colors);
    let mut frames = Vec::new();
    let mut seconds = first;
    for _ in 0..FRAMES {
        run(&mut effects, &scene, seconds);
        frames.push(draw_frame(&scene, &voxels_of(effects.shapes(), effects.views())));
        seconds = between;
    }
    write_strip(&frames, [frame_width(&scene), frame_height(&scene)], path)
}

/// Sets the effect playing; returns the seconds before the first frame and between frames.
fn start(effects: &mut Effects, reference: effects::EffectRef, effect: &Effect, scene: &Scene, colors: &Arc<[Rgb]>) -> (f32, f32) {
    if !effect.loops() {
        effects.play(reference, scene.blocks[0].map(f64::from), colors);
        return (0.05, 0.15);
    }
    let sources: Vec<_> =
        scene.blocks.iter().map(|&block| (reference, Source { block, pose: Pose::UPRIGHT, colors: colors.clone(), air_below: true, influence: 0.0 })).collect();
    effects.set_column([0, 0], &sources);
    (WARM_UP_SECONDS, 0.25)
}

fn run(effects: &mut Effects, scene: &Scene, seconds: f32) {
    let camera = [scene.blocks[0][0] as f64, 0.0, 0.0];
    let frame = Frame { camera, wind: WIND, seconds: STEP_SECONDS };
    for _ in 0..(seconds / STEP_SECONDS).round() as usize {
        effects.step(&frame, |_| 0.0);
    }
}

fn scene(content: &Content, effect: &Effect) -> Scene {
    // A solid block shows a break best; any block that plays it will do.
    let playing = |variant: &&Variant| plays(content, variant.id.as_str(), effect);
    let solid = |variant: &&Variant| content.block_of(variant.id.as_str()).is_some_and(|block| block.opaque);
    let variant = content.variants().filter(playing).find(solid).or_else(|| content.variants().find(playing));
    let model = variant.map(|variant| variant.model.bake());
    let blocks_wanted = if effect.loops() { (PREVIEW_RATE / rate(effect)).ceil() } else { 1.0 };
    let side = (blocks_wanted.sqrt().ceil() as i32).clamp(1, WIDEST_SQUARE);
    let height = if effect.emitters.iter().any(|emitter| emitter.needs_air_below) { HANG_BLOCKS } else { 0 };
    let blocks: Vec<[i32; 3]> = (0..side * side).map(|index| [index % side, height, index / side]).collect();
    let count = side;
    let top = f64::from(height) + 1.0 + if effect.loops() { 2.5 } else { 1.5 };
    // The wind blows to the right, so leave more room there.
    let show_blocks = effect.loops() && model.is_some();
    Scene { model, blocks, show_blocks, left: -1.5, right: f64::from(count) + 3.0, top }
}

/// Whether the block of `variant` plays `effect`: on and on, or at a trigger.
fn plays(content: &Content, variant: &str, effect: &Effect) -> bool {
    let block = content.block_of(variant).expect("a variant belongs to a block");
    let id = &effect.id;
    if effect.loops() { block.effects.ambient.contains(id) } else { block.effects.triggered.values().any(|played| played == id) }
}

/// Particles per second from one block.
fn rate(effect: &Effect) -> f32 {
    effect.emitters.iter().map(|emitter| if let Spawn::PerSecond(rate) = emitter.spawn { rate } else { 0.0 }).sum()
}

fn frame_width(scene: &Scene) -> usize {
    ((scene.right - scene.left) * PIXELS_PER_BLOCK).round() as usize
}

fn frame_height(scene: &Scene) -> usize {
    ((scene.top + 0.5) * PIXELS_PER_BLOCK).round() as usize
}

/// One voxel of a particle's shape, ready to paint: its middle (blocks), its side, color and opacity.
struct Speck {
    center: [f64; 3],
    side: f64,
    color: Rgb,
    opacity: f32,
}

/// Every voxel of every particle's shape, turned and scaled as the particle is.
fn voxels_of(shapes: &[Shape], particles: impl Iterator<Item = ParticleView>) -> Vec<Speck> {
    let mut specks = Vec::new();
    for particle in particles {
        let shape = &shapes[particle.shape].model;
        let side = particle.scale / VOXELS_PER_SIDE as f32;
        let size = shape.size();
        for (x, y, z) in (0..size[2]).flat_map(|z| (0..size[1]).flat_map(move |y| (0..size[0]).map(move |x| (x, y, z)))) {
            let Some(color) = shape.color_at(x, y, z) else { continue };
            let offset: [f32; 3] = std::array::from_fn(|axis| ([x, y, z][axis] as f32 + 0.5 - size[axis] as f32 / 2.0) * side);
            let turned = rotate(particle.rotation, offset);
            specks.push(Speck {
                center: std::array::from_fn(|axis| particle.center[axis] + f64::from(turned[axis])),
                side: f64::from(side),
                color: shine(tint(color, particle.color), particle.glow),
                opacity: particle.opacity,
            });
        }
    }
    specks
}

/// `v` turned by the unit quaternion `q` (`[x, y, z, w]`).
fn rotate(q: [f32; 4], v: [f32; 3]) -> [f32; 3] {
    let cross = |a: [f32; 3], b: [f32; 3]| [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
    let axis = [q[0], q[1], q[2]];
    let inner = cross(axis, v);
    let twice = cross(axis, std::array::from_fn(|i| inner[i] + q[3] * v[i]));
    std::array::from_fn(|i| v[i] + 2.0 * twice[i])
}

/// A shape's voxel color multiplied by the particle's tint (white keeps it).
fn tint(color: Rgb, by: Rgb) -> Rgb {
    std::array::from_fn(|channel| (u16::from(color[channel]) * u16::from(by[channel]) / 255) as u8)
}

/// One frame: ground, the blocks seen from the front, then the particles' voxels far to near.
fn draw_frame(scene: &Scene, specks: &[Speck]) -> Vec<Rgb> {
    let (width, height) = (frame_width(scene), frame_height(scene));
    let mut canvas = Canvas { pixels: vec![BACKGROUND; width * height], width, height, scene };
    canvas.fill([scene.left, -0.5], [scene.right, 0.0], GROUND, 1.0);
    if scene.show_blocks {
        scene.blocks.iter().for_each(|&block| canvas.block(block));
    }
    let mut ordered: Vec<&Speck> = specks.iter().collect();
    ordered.sort_by(|a, b| b.center[2].total_cmp(&a.center[2]));
    for speck in ordered {
        let half = speck.side / 2.0;
        let [x, y, _] = speck.center;
        canvas.fill([x - half, y - half], [x + half, y + half], speck.color, speck.opacity);
    }
    canvas.pixels
}

/// A glowing voxel drawn brighter, as the game's bloom would.
fn shine(color: Rgb, glow: f32) -> Rgb {
    color.map(|channel| (f32::from(channel) * (1.0 + glow * 0.25)).min(255.0) as u8)
}

struct Canvas<'a> {
    pixels: Vec<Rgb>,
    width: usize,
    height: usize,
    scene: &'a Scene,
}

impl Canvas<'_> {
    /// The block's front face: the first voxel along z in each column.
    fn block(&mut self, block: [i32; 3]) {
        let Some(model) = &self.scene.model else { return };
        let side = VOXELS_PER_SIDE;
        let voxel = 1.0 / side as f64;
        for y in 0..side {
            for x in 0..side {
                let Some(color) = (0..side).find_map(|z| model.color_at(x, y, z)) else { continue };
                let low = [f64::from(block[0]) + x as f64 * voxel, f64::from(block[1]) + y as f64 * voxel];
                self.fill(low, [low[0] + voxel, low[1] + voxel], color, 1.0);
            }
        }
    }

    /// Paints the rectangle between two corners (blocks), mixed over what is there by `opacity`.
    fn fill(&mut self, low: [f64; 2], high: [f64; 2], color: Rgb, opacity: f32) {
        let column = |x: f64| (((x - self.scene.left) * PIXELS_PER_BLOCK).round().max(0.0) as usize).min(self.width);
        let row = |y: f64| (((self.scene.top - y) * PIXELS_PER_BLOCK).round().max(0.0) as usize).min(self.height);
        for pixel_row in row(high[1])..row(low[1]).max(row(high[1]) + 1).min(self.height) {
            for pixel_column in column(low[0])..column(high[0]).max(column(low[0]) + 1).min(self.width) {
                let at = &mut self.pixels[pixel_row * self.width + pixel_column];
                *at = std::array::from_fn(|channel| {
                    (f32::from(at[channel]) * (1.0 - opacity) + f32::from(color[channel]) * opacity).round() as u8
                });
            }
        }
    }
}

fn write_strip(frames: &[Vec<Rgb>], [frame_width, frame_height]: [usize; 2], path: &Path) -> Result<(), String> {
    let width = frames.len() * frame_width + (frames.len() + 1) * GAP_PIXELS;
    let total_height = frame_height + 2 * GAP_PIXELS;
    let mut pixels = vec![[24, 26, 30]; width * total_height];
    for (index, frame) in frames.iter().enumerate() {
        let left = GAP_PIXELS + index * (frame_width + GAP_PIXELS);
        for (at, &color) in frame.iter().enumerate() {
            pixels[(GAP_PIXELS + at / frame_width) * width + left + at % frame_width] = color;
        }
    }
    write_rgb_png(&pixels, width, total_height, path)
}
