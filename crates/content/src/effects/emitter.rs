//! One emitter of an effect: where its particles appear, how many, how they
//! move, and how they look over their life. Files give places in the block's
//! voxels (0 to 30, like model boxes); checked emitters hold blocks. A particle
//! is one of the emitter's shapes (small voxel models), or a single voxel.

use serde::Deserialize;

use super::shape::ShapeFile;
use super::EmitterResponse;
use crate::model::{ModelDefinition, Rgb, VOXELS_PER_SIDE, parse_hex};
use crate::world::check::require;

/// The highest voxel coordinate inside a block.
const LAST_VOXEL: u8 = (VOXELS_PER_SIDE - 1) as u8;
/// The most particles one burst may spawn.
const LARGEST_BURST: u32 = 256;
/// The most particles a steady stream may spawn per second from one block.
const FASTEST_STREAM: f32 = 200.0;
/// The longest a particle may live, in seconds.
const LONGEST_LIFE: f32 = 60.0;
/// The most shapes one emitter picks from.
const MOST_SHAPES: usize = 4;
const WRONG_COLORS: &str = "'colors' must be a list of '#rrggbb' colors, or \"block\" for the colors of the block playing it; \
                            only an emitter with 'shapes' may leave it out, to keep the shapes' own colors";

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct EmitterFile {
    #[serde(default)]
    per_second: Option<f32>,
    #[serde(default)]
    burst: Option<u32>,
    #[serde(default)]
    from: Option<[u8; 3]>,
    #[serde(default)]
    to: Option<[u8; 3]>,
    lifetime: [f32; 2],
    #[serde(default)]
    velocity: Option<VelocityFile>,
    #[serde(default)]
    gravity: f32,
    #[serde(default)]
    drag: f32,
    #[serde(default)]
    wind: f32,
    #[serde(default)]
    flutter: f32,
    #[serde(default)]
    spin: f32,
    size: [f32; 2],
    #[serde(default)]
    shapes: Vec<ShapeFile>,
    #[serde(default)]
    colors: Option<ColorsFile>,
    #[serde(default)]
    fade_to: Option<String>,
    #[serde(default = "fully_opaque")]
    opacity: f32,
    #[serde(default)]
    fade: f32,
    #[serde(default)]
    glow: f32,
    #[serde(default)]
    lands: bool,
    #[serde(default)]
    needs_air_below: bool,
    #[serde(default)]
    response: EmitterResponse,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct VelocityFile {
    min: [f32; 3],
    max: [f32; 3],
}

#[derive(Deserialize)]
#[serde(untagged)]
enum ColorsFile {
    Named(String),
    List(Vec<String>),
}

/// When an emitter spawns: a steady stream while its effect plays, or all at once.
#[derive(Clone, Copy, Debug)]
pub enum Spawn {
    PerSecond(f32),
    Burst(u32),
}

/// Particle colors: one picked at random per particle from a list, or from the
/// voxels of the block playing the effect (leaves of each tree, a broken block),
/// tinting the shape's own colors; or just the shapes' own colors.
#[derive(Clone, Debug)]
pub enum EmitterColors {
    Fixed(Vec<Rgb>),
    Block,
    Own,
}

/// A checked emitter. Places are in blocks inside the block playing the effect
/// (0 to 1 on each axis, y up), speeds in blocks per second.
#[derive(Clone)]
pub struct Emitter {
    pub spawn: Spawn,
    /// The box particles appear in: its lowest corner and its highest.
    pub from: [f32; 3],
    pub to: [f32; 3],
    /// Seconds a particle lives: `[shortest, longest]`.
    pub lifetime: [f32; 2],
    /// Slowest and fastest starting speed on each axis.
    pub velocity: [[f32; 3]; 2],
    /// Pull down in blocks per second squared; below 0 the particle rises (smoke).
    pub gravity: f32,
    /// Share of its speed a particle loses per second.
    pub drag: f32,
    /// How much the wind carries it, from 0 to 1.
    pub wind: f32,
    /// How far it swings from side to side, in blocks (a falling leaf).
    pub flutter: f32,
    /// Fastest tumble, in degrees per second.
    pub spin: f32,
    /// How big each voxel of the shape is at birth and at death, in block voxels (1 is a block's voxel).
    pub size: [f32; 2],
    /// The shapes a particle is one of, picked at random; empty for a single voxel.
    pub shapes: Vec<ModelDefinition>,
    pub colors: EmitterColors,
    /// The color it turns to by its death, if it changes.
    pub fade_to: Option<Rgb>,
    /// From 0 (invisible) to 1.
    pub opacity: f32,
    /// Seconds before its death over which it fades out.
    pub fade: f32,
    /// How brightly it shines by itself; 0 is lit by the world only.
    pub glow: f32,
    /// Stops on the ground and lies there until it dies.
    pub lands: bool,
    /// Plays only from blocks with air right below them.
    pub needs_air_below: bool,
    pub response: EmitterResponse,
}

impl EmitterFile {
    pub(crate) fn check(&self) -> Result<Emitter, String> {
        self.check_motion()?;
        self.check_look()?;
        let (from, to) = self.spawn_box()?;
        Ok(Emitter {
            spawn: self.spawn()?,
            from,
            to,
            lifetime: self.lifetime,
            velocity: self.velocity.as_ref().map_or([[0.0; 3]; 2], |velocity| [velocity.min, velocity.max]),
            gravity: self.gravity,
            drag: self.drag,
            wind: self.wind,
            flutter: self.flutter,
            spin: self.spin,
            size: self.size,
            shapes: self.shapes()?,
            colors: self.colors()?,
            fade_to: self.fade_to.as_deref().map(parse_color).transpose()?,
            opacity: self.opacity,
            fade: self.fade,
            glow: self.glow,
            lands: self.lands,
            needs_air_below: self.needs_air_below,
            response: self.response.check()?,
        })
    }

    fn spawn(&self) -> Result<Spawn, String> {
        match (self.per_second, self.burst) {
            (Some(rate), None) => {
                require(rate > 0.0 && rate <= FASTEST_STREAM, &format!("'per_second' must be above 0 and at most {FASTEST_STREAM}"))?;
                Ok(Spawn::PerSecond(rate))
            }
            (None, Some(count)) => {
                require((1..=LARGEST_BURST).contains(&count), &format!("'burst' must be from 1 to {LARGEST_BURST}"))?;
                Ok(Spawn::Burst(count))
            }
            _ => Err("set exactly one of 'per_second' (a steady stream) and 'burst' (all at once)".to_string()),
        }
    }

    /// The spawn box in blocks: the whole block unless `from` and `to` (inclusive voxels) narrow it.
    fn spawn_box(&self) -> Result<([f32; 3], [f32; 3]), String> {
        let from = self.from.unwrap_or([0; 3]);
        let to = self.to.unwrap_or([LAST_VOXEL; 3]);
        let inside = (0..3).all(|axis| from[axis] <= to[axis] && to[axis] <= LAST_VOXEL);
        require(inside, &format!("'from' and 'to' must be voxels from 0 to {LAST_VOXEL} with 'from' no higher than 'to'"))?;
        let corner = |voxel: [u8; 3], past: u8| voxel.map(|coordinate| f32::from(coordinate + past) / VOXELS_PER_SIDE as f32);
        Ok((corner(from, 0), corner(to, 1)))
    }

    fn check_motion(&self) -> Result<(), String> {
        let [shortest, longest] = self.lifetime;
        require(
            shortest > 0.0 && shortest <= longest && longest <= LONGEST_LIFE,
            &format!("'lifetime' must be [shortest, longest] seconds, above 0 and at most {LONGEST_LIFE}"),
        )?;
        let speeds = self.velocity.as_ref().map_or(Vec::new(), |velocity| [velocity.min, velocity.max].concat());
        require(speeds.iter().all(|speed| speed.is_finite() && speed.abs() <= 30.0), "'velocity' speeds must be from -30 to 30 blocks per second")?;
        check_between("gravity", self.gravity, -60.0, 60.0)?;
        check_between("drag", self.drag, 0.0, 20.0)?;
        check_between("wind", self.wind, 0.0, 1.0)?;
        check_between("flutter", self.flutter, 0.0, 4.0)?;
        check_between("spin", self.spin, 0.0, 2000.0)
    }

    fn check_look(&self) -> Result<(), String> {
        let largest = VOXELS_PER_SIDE as f32;
        require(
            self.size.iter().all(|size| size.is_finite() && (0.0..=largest).contains(size)) && self.size.iter().any(|&size| size > 0.0),
            &format!("'size' must be [at birth, at death]: how big each voxel is, in block voxels, from 0 to {largest}, not both 0"),
        )?;
        require(self.opacity > 0.0 && self.opacity <= 1.0, "'opacity' must be above 0 and at most 1")?;
        check_between("fade", self.fade, 0.0, LONGEST_LIFE)?;
        check_between("glow", self.glow, 0.0, 50.0)
    }

    fn shapes(&self) -> Result<Vec<ModelDefinition>, String> {
        require(self.shapes.len() <= MOST_SHAPES, &format!("'shapes' may list at most {MOST_SHAPES} shapes"))?;
        self.shapes.iter().enumerate().map(|(index, shape)| shape.check().map_err(|message| format!("shape {}: {message}", index + 1))).collect()
    }

    fn colors(&self) -> Result<EmitterColors, String> {
        match &self.colors {
            Some(colors) => colors.parse(),
            None if self.shapes.is_empty() => Err(WRONG_COLORS.to_string()),
            None => Ok(EmitterColors::Own),
        }
    }
}

impl ColorsFile {
    fn parse(&self) -> Result<EmitterColors, String> {
        match self {
            ColorsFile::Named(name) if name == "block" => Ok(EmitterColors::Block),
            ColorsFile::List(list) if !list.is_empty() => {
                Ok(EmitterColors::Fixed(list.iter().map(|color| parse_color(color)).collect::<Result<_, _>>()?))
            }
            _ => Err(WRONG_COLORS.to_string()),
        }
    }
}

fn check_between(field: &str, value: f32, min: f32, max: f32) -> Result<(), String> {
    require(value.is_finite() && (min..=max).contains(&value), &format!("'{field}' must be from {min} to {max}, found {value}"))
}

fn parse_color(text: &str) -> Result<Rgb, String> {
    parse_hex(text).ok_or_else(|| format!("'{text}' is not a '#rrggbb' color"))
}

fn fully_opaque() -> f32 {
    1.0
}
