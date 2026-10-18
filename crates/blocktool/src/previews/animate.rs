//! Animation previews: a creature plays short clips (standing, walking, walking
//! slowly, stepping sideways, starting and stopping, jumping, looking around, swinging its arm,
//! flying, and each action its animation shows: crouching, eating, placing)
//! through the same `Animator` the game runs, each saved as a looping animated
//! PNG seen from its front right and its right side, over ground tiles that
//! slide back as it walks (feet that slip show against them), plus a still
//! sheet of a few of its frames, top to bottom (`_frames.png`), for viewers that
//! do not play animated PNGs. With `--before`, the same clip from an older copy
//! of the definitions plays on the left.

use std::fs::File;
use std::io::BufWriter;
use std::path::Path;
use std::time::{Duration, Instant};

use animation::{Animator, Observed};
use content::{ACTIONS, Content, EntityType, Inputs, Movement, Rgb, VOXELS_PER_SIDE};
use picture::{Ground, PosedFigure};

use super::write_rgb_png;

const STEPS_PER_SECOND: f32 = 60.0;
/// Frames per second of the saved loops; every third step is drawn.
const FPS: u16 = 20;
const STEPS_PER_FRAME: usize = 3;
const VIEW_PIXELS: usize = 280;
const GAP_PIXELS: usize = 10;
const BACKGROUND: Rgb = [40, 44, 52];
const DIVIDER: Rgb = [90, 96, 108];
/// Front right from a little above, then straight at the right side (the creature faces +x, its right is +z).
const VIEWS: [[f32; 3]; 2] = [[-1.0, -0.35, -0.7], [0.0, -0.08, -1.0]];
/// The same creature number every run, so loops compare between runs.
const SEED: u32 = 7;
/// Frames on a clip's still sheet, evenly spaced through it.
const SHEET_FRAMES: usize = 6;

/// What a clip has the creature do at one moment.
#[derive(Clone, Copy, Default)]
struct Doing {
    /// Speed toward the east (where it starts looking), as a share of its walk speed.
    forward: f32,
    /// Speed toward the south (its right while it looks east), as a share of its walk speed.
    right: f32,
    /// Starts a jump (from the ground).
    jump: bool,
    flying: bool,
    swinging: bool,
    look_yaw: f32,
    look_pitch: f32,
    /// Bit `n` set while it does `ACTIONS[n]`.
    actions: u32,
}

struct Clip {
    name: &'static str,
    /// Whether it jumps, so the view leaves room above.
    jumps: bool,
    /// Whether it flies, so creatures that cannot fly skip it.
    flies: bool,
    /// The action it shows, so creatures whose animation does not show it skip it.
    action: Option<&'static str>,
    /// Played before the first frame, so the clip starts mid-motion.
    warm_up: f32,
    seconds: fn(&EntityType) -> f32,
    doing: fn(f32) -> Doing,
}

const CLIPS: [Clip; 14] = [
    Clip { name: "idle", jumps: false, flies: false, action: None, warm_up: 0.0, seconds: |_| 4.0, doing: |_| Doing::default() },
    Clip { name: "walk", jumps: false, flies: false, action: None, warm_up: 1.0, seconds: two_strides, doing: |_| Doing { forward: 1.0, ..Doing::default() } },
    Clip { name: "slow_walk", jumps: false, flies: false, action: None, warm_up: 1.0, seconds: |entity| 2.5 * two_strides(entity), doing: |_| Doing { forward: 0.4, ..Doing::default() } },
    Clip { name: "sideways", jumps: false, flies: false, action: None, warm_up: 0.5, seconds: |_| 4.0, doing: |t| Doing { right: if t < 2.0 { 1.0 } else { -1.0 }, ..Doing::default() } },
    Clip { name: "start_stop", jumps: false, flies: false, action: None, warm_up: 0.0, seconds: |_| 3.0, doing: |t| Doing { forward: if (0.5..2.0).contains(&t) { 1.0 } else { 0.0 }, ..Doing::default() } },
    Clip { name: "jump", jumps: true, flies: false, action: None, warm_up: 0.0, seconds: |_| 1.6, doing: |t| Doing { jump: (0.3..0.35).contains(&t), ..Doing::default() } },
    Clip { name: "run_jump", jumps: true, flies: false, action: None, warm_up: 1.0, seconds: |_| 1.6, doing: |t| Doing { forward: 1.0, jump: (0.3..0.35).contains(&t), ..Doing::default() } },
    Clip { name: "look", jumps: false, flies: false, action: None, warm_up: 0.0, seconds: |_| 4.0, doing: look_around },
    Clip { name: "swing", jumps: false, flies: false, action: None, warm_up: 0.0, seconds: |_| 1.5, doing: |t| Doing { swinging: (0.2..1.05).contains(&t), ..Doing::default() } },
    Clip { name: "fly", jumps: false, flies: true, action: None, warm_up: 1.0, seconds: |_| 2.0, doing: |t| Doing { flying: true, forward: if t > 1.0 { 1.0 } else { 0.0 }, ..Doing::default() } },
    Clip { name: "crouch", jumps: false, flies: false, action: Some("crouch"), warm_up: 0.0, seconds: |_| 5.0, doing: crouch },
    Clip { name: "place", jumps: false, flies: false, action: Some("place"), warm_up: 0.0, seconds: |_| 1.5, doing: |t| Doing { swinging: (0.2..1.05).contains(&t), actions: action_bit("place") * u32::from((0.2..1.3).contains(&t)), ..Doing::default() } },
    Clip { name: "eat", jumps: false, flies: false, action: Some("eat"), warm_up: 0.0, seconds: |_| 5.0, doing: |t| Doing { actions: action_bit("eat") * u32::from((0.4..4.2).contains(&t)), ..Doing::default() } },
    Clip { name: "sit", jumps: false, flies: false, action: Some("sit"), warm_up: 0.0, seconds: |_| 5.0, doing: |t| Doing { actions: action_bit("sit") * u32::from((0.4..4.0).contains(&t)), ..Doing::default() } },
];

/// Two whole strides at walk speed, so the walk loops without a seam.
fn two_strides(entity: &EntityType) -> f32 {
    let Movement::Walk(walk) = entity.movement;
    entity.animation.as_ref().map_or(1.0, |animation| 2.0 * animation.stride / walk.speed)
}

/// Crouches, sneaks forward at the speed the game crouches at, stops, then stands up.
fn crouch(t: f32) -> Doing {
    let crouching = (0.4..4.4).contains(&t);
    let forward = if (1.4..3.6).contains(&t) { 0.3 } else { 0.0 };
    Doing { forward, actions: action_bit("crouch") * u32::from(crouching), ..Doing::default() }
}

fn action_bit(name: &str) -> u32 {
    1 << ACTIONS.iter().position(|action| *action == name).expect("one of ACTIONS")
}

/// Whether the creature's animation moves anything differently while it does `action`, mid-swing (placing shows only then).
fn shows(entity: &EntityType, action: &str) -> bool {
    let Some(animation) = &entity.animation else { return false };
    let index = ACTIONS.iter().position(|name| *name == action).expect("one of ACTIONS");
    let without = Inputs { swing: 0.5, ..Inputs::default() };
    let mut doing = without;
    doing.actions[index] = 1.0;
    let parts = entity.parts.len();
    let still = animation.evaluate(&without, parts);
    animation.evaluate(&doing, parts).iter().zip(&still).any(|(a, b)| (a.pitch, a.yaw, a.roll, a.offset) != (b.pitch, b.yaw, b.roll, b.offset))
}

/// Turns the head right, then left past where the body follows, while looking up and down.
fn look_around(t: f32) -> Doing {
    let turn = (t / 4.0 * std::f32::consts::TAU).sin();
    let nod = (t / 2.0 * std::f32::consts::TAU).sin();
    Doing { look_yaw: 95.0 * turn, look_pitch: 35.0 * nod, ..Doing::default() }
}

/// Writes every clip of `entity` (and of the same creature in `before`, on the left).
pub fn write_clips(content: &Content, entity: &EntityType, before: Option<&Content>, out_dir: &Path) -> Result<(), String> {
    let older = match before {
        Some(before) => Some(before.entity(entity.id.as_str()).ok_or_else(|| format!("the --before definitions have no creature '{}'", entity.id))?),
        None => None,
    };
    let gravity = content.world_types().find(|world| world.home).map_or(32.0, |world| world.physics.gravity);
    let Movement::Walk(walk) = entity.movement;
    // A creature skips the flying clip when it cannot fly, and an action's clip when its animation does not show it.
    let plays = |clip: &&Clip| (!clip.flies || walk.fly_speed.is_some()) && clip.action.is_none_or(|action| shows(entity, action));
    for clip in CLIPS.iter().filter(plays) {
        // Both sides play for as long as the current creature's clip, so they stay in step.
        let seconds = (clip.seconds)(entity);
        let mut posing = Duration::ZERO;
        let mut frames = play(content, entity, clip, seconds, gravity, &mut posing);
        let frame_count = frames.len();
        if let (Some(before), Some(older)) = (before, older) {
            let mut ignored = Duration::ZERO;
            let left = play(before, older, clip, seconds, gravity, &mut ignored);
            frames = left.into_iter().zip(frames).map(|(left, right)| side_by_side(&left, &right)).collect();
        }
        let path = out_dir.join(format!("animate_{}_{}.png", entity.id.as_str().replace([':', '/'], "_"), clip.name));
        let width = frame_width(if before.is_some() { 2 } else { 1 });
        let height = VIEW_PIXELS + 2 * GAP_PIXELS;
        write_rgb_apng(&frames, width, height, &path)?;
        let sheet: Vec<Rgb> = (0..SHEET_FRAMES.min(frame_count)).flat_map(|index| frames[index * frame_count / SHEET_FRAMES.min(frame_count)].iter().copied()).collect();
        write_rgb_png(&sheet, width, sheet.len() / width, &path.with_file_name(format!("{}_frames.png", path.file_stem().expect("named above").to_string_lossy())))?;
        let micros = posing.as_secs_f64() * 1e6 / (frame_count * STEPS_PER_FRAME) as f64;
        println!("{} ({} frames, {micros:.1} µs per step to animate and pose)", path.display(), frame_count);
    }
    Ok(())
}

/// The clip's frames, each its views side by side. `posing` adds up the time spent animating and posing.
fn play(content: &Content, entity: &EntityType, clip: &Clip, seconds: f32, gravity: f32, posing: &mut Duration) -> Vec<Vec<Rgb>> {
    let figure = PosedFigure::new(content, entity, &content.starting_look(entity));
    let Movement::Walk(walk) = entity.movement;
    let jump_blocks = if clip.jumps { walk.jump_speed * walk.jump_speed / (2.0 * gravity) } else { 0.0 };
    let framing = Framing::of(entity, jump_blocks);
    let mut animator = Animator::new(SEED);
    let mut body = Body::default();
    let dt = 1.0 / STEPS_PER_SECOND;
    let warm_steps = (clip.warm_up * STEPS_PER_SECOND).round() as usize;
    let steps = (seconds * STEPS_PER_SECOND).round() as usize;
    let mut frames = Vec::new();
    for index in 0..warm_steps + steps {
        let t = (index as f32 - warm_steps as f32) * dt;
        let doing = (clip.doing)(t.max(0.0));
        let observed = body.move_by(&doing, walk.speed, walk.jump_speed, gravity, dt);
        let started = Instant::now();
        let step = animator.step(entity, dt, &observed);
        let placements = animation::turned(&animation::pose(entity, &step.inputs), step.body_yaw);
        if index >= warm_steps {
            *posing += started.elapsed();
        }
        if index >= warm_steps && (index - warm_steps).is_multiple_of(STEPS_PER_FRAME) {
            let ground = Ground { below: body.height, moved: [body.moved, body.moved_right] };
            let views = VIEWS.map(|direction| figure.render(&placements, Some(ground), direction, framing.center(body.height), framing.half_extent, VIEW_PIXELS));
            frames.push(join_views(&views));
        }
    }
    frames
}

/// Where the clip's creature is: how far it has come and how high it is.
#[derive(Default)]
struct Body {
    moved: f32,
    moved_right: f32,
    height: f32,
    rise: f32,
}

impl Body {
    /// One step of the clip's motion, and what the game would see of it.
    fn move_by(&mut self, doing: &Doing, walk_speed: f32, jump_speed: f32, gravity: f32, dt: f32) -> Observed {
        if doing.jump && self.on_ground(doing) {
            self.rise = jump_speed;
        }
        self.fall(doing.flying, gravity, dt);
        let speed = doing.forward * walk_speed;
        let across = doing.right * walk_speed;
        self.moved += speed * dt;
        self.moved_right += across * dt;
        Observed {
            velocity: [speed, self.rise, across],
            on_ground: self.on_ground(doing) && self.rise <= 0.0,
            flying: doing.flying,
            swinging: doing.swinging,
            look_yaw: doing.look_yaw,
            look_pitch: doing.look_pitch,
            actions: doing.actions,
        }
    }

    fn on_ground(&self, doing: &Doing) -> bool {
        self.height <= 0.0 && !doing.flying
    }

    /// Rises and falls with gravity while off the ground, unless flying.
    fn fall(&mut self, flying: bool, gravity: f32, dt: f32) {
        let airborne = self.height > 0.0 || self.rise > 0.0;
        if flying || !airborne {
            self.rise = 0.0;
            return;
        }
        self.rise -= gravity * dt;
        self.height = (self.height + self.rise * dt).max(0.0);
    }
}

/// A fixed view of the creature for a whole clip, roomy enough for its limbs to swing out and for a jump.
struct Framing {
    rest_center: [f32; 3],
    half_extent: f32,
    /// Voxels the camera stays raised by, half the highest jump.
    raise: f32,
}

impl Framing {
    fn of(entity: &EntityType, jump_blocks: f32) -> Self {
        let low = [0, 1, 2].map(|axis| entity.parts.iter().map(|part| part.at[axis] as f32).fold(0.0, f32::min));
        let high = [0, 1, 2].map(|axis| entity.parts.iter().map(|part| (part.at[axis] + part.size[axis] as i32) as f32).fold(0.0, f32::max));
        let size = [0, 1, 2].map(|axis| high[axis] - low[axis]);
        let raise = jump_blocks * VOXELS_PER_SIDE as f32 / 2.0;
        let half_extent = 0.5 * size[1].max(size[0].hypot(size[2])) + 7.0 + raise;
        Self { rest_center: [0, 1, 2].map(|axis| (low[axis] + high[axis]) / 2.0), half_extent, raise }
    }

    /// The view's center in the creature's frame while it is `height` blocks off the ground: it stays put over the ground.
    fn center(&self, height: f32) -> [f32; 3] {
        let [x, y, z] = self.rest_center;
        [x, y + self.raise - height * VOXELS_PER_SIDE as f32, z]
    }
}

fn frame_width(sides: usize) -> usize {
    let one = VIEWS.len() * VIEW_PIXELS + (VIEWS.len() + 1) * GAP_PIXELS;
    sides * one + (sides - 1) * GAP_PIXELS
}

fn join_views(views: &[Vec<Option<Rgb>>]) -> Vec<Rgb> {
    let width = frame_width(1);
    let height = VIEW_PIXELS + 2 * GAP_PIXELS;
    let mut pixels = vec![BACKGROUND; width * height];
    for (index, view) in views.iter().enumerate() {
        let left = GAP_PIXELS + index * (VIEW_PIXELS + GAP_PIXELS);
        for (at, color) in view.iter().enumerate() {
            if let Some(color) = color {
                pixels[(GAP_PIXELS + at / VIEW_PIXELS) * width + left + at % VIEW_PIXELS] = *color;
            }
        }
    }
    pixels
}

/// Two frames side by side with a divider: before on the left, after on the right.
fn side_by_side(left: &[Rgb], right: &[Rgb]) -> Vec<Rgb> {
    let one = frame_width(1);
    let height = left.len() / one;
    let mut pixels = Vec::with_capacity(frame_width(2) * height);
    for row in 0..height {
        pixels.extend_from_slice(&left[row * one..(row + 1) * one]);
        pixels.extend(std::iter::repeat_n(DIVIDER, GAP_PIXELS));
        pixels.extend_from_slice(&right[row * one..(row + 1) * one]);
    }
    pixels
}

/// Frames of `width` by `height` pixels as an animated PNG that loops forever at `FPS`.
fn write_rgb_apng(frames: &[Vec<Rgb>], width: usize, height: usize, path: &Path) -> Result<(), String> {
    let error = |err: &dyn std::fmt::Display| format!("{}: {err}", path.display());
    let file = File::create(path).map_err(|err| error(&err))?;
    let mut encoder = png::Encoder::new(BufWriter::new(file), width as u32, height as u32);
    encoder.set_color(png::ColorType::Rgb);
    encoder.set_depth(png::BitDepth::Eight);
    encoder.set_animated(frames.len() as u32, 0).map_err(|err| error(&err))?;
    encoder.set_frame_delay(1, FPS).map_err(|err| error(&err))?;
    let mut writer = encoder.write_header().map_err(|err| error(&err))?;
    for frame in frames {
        writer.write_image_data(frame.as_flattened()).map_err(|err| error(&err))?;
    }
    writer.finish().map_err(|err| error(&err))
}
