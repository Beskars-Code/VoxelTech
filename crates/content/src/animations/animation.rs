//! An animation file (`definitions/animations/*.json`): how a kind of creature
//! moves, as formulas per part, grouped in weighted layers. Creatures that
//! share one (players and, later, zombies) need every part it moves.

use std::collections::BTreeMap;

use serde::Deserialize;

use super::formula::Formula;
use super::inputs::{Inputs, input_names};
use crate::content_id::{ContentId, valid_id_part};

/// A part's channels, in this order: pitch, yaw, roll, then its offset along x, y and z.
const CHANNELS: usize = 6;

/// An animation as its file defines it, naming the parts it moves.
pub(crate) struct AnimationDefinition {
    pub(crate) id: ContentId,
    stride: f32,
    lets: Vec<Formula>,
    layers: Vec<LayerDefinition>,
}

struct LayerDefinition {
    weight: Formula,
    motions: BTreeMap<String, Motion>,
}

/// An animation made for one creature: the parts it moves, by index.
#[derive(Clone)]
pub struct Animation {
    pub id: ContentId,
    /// Blocks walked per stride.
    pub stride: f32,
    /// The file's `let` values, in order; each sees the inputs and the values before it.
    lets: Vec<Formula>,
    layers: Vec<Layer>,
}

#[derive(Clone)]
struct Layer {
    weight: Formula,
    motions: Vec<(usize, Motion)>,
}

/// Formulas for how one part turns and moves; a channel left out stays at rest.
#[derive(Clone)]
struct Motion([Option<Formula>; CHANNELS]);

/// How far a part turns (degrees) and moves (voxels) on its joint, from where it rests.
#[derive(Clone, Copy, Default)]
pub struct PartMotion {
    /// About its left-right axis, raising its front: a hanging limb swings forward, a head looks up, a body leans back.
    pub pitch: f32,
    /// About its up axis, toward its right.
    pub yaw: f32,
    /// About its front axis, tipping its top toward its right (a hanging limb's end swings to its left).
    pub roll: f32,
    /// Voxels toward its front, up and toward its right.
    pub offset: [f32; 3],
}

impl Animation {
    /// Every part's motion for these inputs, in part order: each layer's formulas times its weight, added up.
    pub fn evaluate(&self, inputs: &Inputs, part_count: usize) -> Vec<PartMotion> {
        let mut values = inputs.values();
        for value in &self.lets {
            values.push(value.evaluate(&values));
        }
        let mut channels = vec![[0.0; CHANNELS]; part_count];
        for layer in &self.layers {
            layer.add_to(&mut channels, &values);
        }
        channels
            .into_iter()
            .map(|[pitch, yaw, roll, x, y, z]| PartMotion {
                pitch: pitch as f32,
                yaw: yaw as f32,
                roll: roll as f32,
                offset: [x as f32, y as f32, z as f32],
            })
            .collect()
    }
}

impl Layer {
    fn add_to(&self, channels: &mut [[f64; CHANNELS]], values: &[f64]) {
        let weight = self.weight.evaluate(values);
        if weight == 0.0 {
            return;
        }
        for (part, motion) in &self.motions {
            for (total, formula) in channels[*part].iter_mut().zip(&motion.0) {
                *total += formula.as_ref().map_or(0.0, |formula| weight * formula.evaluate(values));
            }
        }
    }
}

impl AnimationDefinition {
    /// This animation for a creature with these parts, in part order. Fails when it moves a part the creature lacks.
    pub(crate) fn for_parts(&self, parts: &[&str]) -> Result<Animation, String> {
        let mut layers = Vec::new();
        for layer in &self.layers {
            let mut motions = Vec::new();
            for (name, motion) in &layer.motions {
                let index = parts.iter().position(|part| part == name).ok_or_else(|| {
                    format!("'animation': '{}' moves part '{name}', which this creature does not have; its parts are: {}", self.id, parts.join(", "))
                })?;
                motions.push((index, motion.clone()));
            }
            layers.push(Layer { weight: layer.weight.clone(), motions });
        }
        Ok(Animation { id: self.id.clone(), stride: self.stride, lets: self.lets.clone(), layers })
    }
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct AnimationFile {
    id: ContentId,
    stride: f32,
    #[serde(default, rename = "let")]
    lets: Vec<String>,
    layers: Vec<LayerFile>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct LayerFile {
    name: String,
    #[serde(default)]
    weight: Option<FormulaText>,
    parts: BTreeMap<String, MotionFile>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct MotionFile {
    #[serde(default)]
    pitch: Option<FormulaText>,
    #[serde(default)]
    yaw: Option<FormulaText>,
    #[serde(default)]
    roll: Option<FormulaText>,
    #[serde(default)]
    offset: Option<[FormulaText; 3]>,
}

/// A formula written as JSON: a plain number or the formula's text.
#[derive(Deserialize)]
#[serde(untagged)]
enum FormulaText {
    Number(f64),
    Text(String),
}

impl FormulaText {
    fn parse(&self, names: &[&str]) -> Result<Formula, String> {
        match self {
            FormulaText::Number(value) if value.is_finite() => Ok(Formula::constant(*value)),
            FormulaText::Number(value) => Err(format!("{value} is not a usable number")),
            FormulaText::Text(text) => Formula::parse(text, names),
        }
    }
}

pub(crate) fn parse_animation(text: &str) -> Result<AnimationDefinition, String> {
    let file: AnimationFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    if !(file.stride.is_finite() && file.stride > 0.0) {
        return Err(format!("'stride' must be above 0 blocks, found {}", file.stride));
    }
    let (lets, names) = parse_lets(&file.lets)?;
    if file.layers.is_empty() {
        return Err("'layers' must list at least one".to_string());
    }
    let mut layers = Vec::new();
    let mut layer_names: Vec<&str> = Vec::new();
    for layer in &file.layers {
        check_layer_name(&layer_names, &layer.name)?;
        layer_names.push(&layer.name);
        layers.push(parse_layer(layer, &names).map_err(|message| format!("layer '{}': {message}", layer.name))?);
    }
    Ok(AnimationDefinition { id: file.id, stride: file.stride, lets, layers })
}

fn check_layer_name(taken: &[&str], name: &str) -> Result<(), String> {
    if !valid_id_part(name) || taken.contains(&name) {
        return Err(format!("layer '{name}': names must be unique, in lowercase letters, digits and underscores"));
    }
    Ok(())
}

/// Each `let` line (`name = formula`), and every name formulas may use: the inputs, then the let values.
fn parse_lets(lines: &[String]) -> Result<(Vec<Formula>, Vec<&str>), String> {
    let mut names: Vec<&str> = input_names();
    let mut lets = Vec::new();
    for line in lines {
        let fail = |message: String| format!("'let' line '{line}': {message}");
        let (name, formula) = line.split_once('=').ok_or_else(|| fail("write it as name = formula".to_string()))?;
        let name = name.trim();
        if !valid_id_part(name) || name == "pi" || names.contains(&name) {
            return Err(fail(format!("'{name}' must be a new name in lowercase letters, digits and underscores")));
        }
        lets.push(Formula::parse(formula.trim(), &names).map_err(fail)?);
        names.push(name);
    }
    Ok((lets, names))
}

fn parse_layer(layer: &LayerFile, names: &[&str]) -> Result<LayerDefinition, String> {
    let weight = match &layer.weight {
        Some(weight) => weight.parse(names).map_err(|message| format!("weight: {message}"))?,
        None => Formula::constant(1.0),
    };
    if layer.parts.is_empty() {
        return Err("'parts' must move at least one part".to_string());
    }
    let mut motions = BTreeMap::new();
    for (part, motion) in &layer.parts {
        let motion = parse_motion(motion, names).map_err(|message| format!("part '{part}': {message}"))?;
        motions.insert(part.clone(), motion);
    }
    Ok(LayerDefinition { weight, motions })
}

fn parse_motion(motion: &MotionFile, names: &[&str]) -> Result<Motion, String> {
    let [x, y, z] = motion.offset.as_ref().map(|[x, y, z]| [Some(x), Some(y), Some(z)]).unwrap_or_default();
    let channels = [("pitch", motion.pitch.as_ref()), ("yaw", motion.yaw.as_ref()), ("roll", motion.roll.as_ref()), ("offset x", x), ("offset y", y), ("offset z", z)];
    if channels.iter().all(|(_, text)| text.is_none()) {
        return Err("give it a pitch, yaw, roll or offset".to_string());
    }
    let mut parsed: [Option<Formula>; CHANNELS] = Default::default();
    for (slot, (channel, text)) in parsed.iter_mut().zip(channels) {
        *slot = text.map(|text| text.parse(names)).transpose().map_err(|message| format!("{channel}: {message}"))?;
    }
    Ok(Motion(parsed))
}
