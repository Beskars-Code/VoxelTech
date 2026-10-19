//! How a block's voxels take light: how rough they are, how much they reflect
//! (specular), whether they are metal, and how much that changes from voxel to
//! voxel (rougher here, a face tilted there), as Unreal's materials take them.
//! Surface presets (`definitions/surfaces/`) name looks blocks share (rock,
//! soil, metal ore); a block takes one or writes its own values, for all its
//! voxels and for some colors apart (an ore's flecks); a variant changes them
//! on top.

use std::collections::BTreeMap;

use serde::Deserialize;

use crate::content_id::ContentId;
use crate::model::{DetailsDefinition, Palette, Rgb};

/// How a surface takes light, each from 0 to 1: `roughness` 0 is a mirror and 1 fully matte, `specular` how much a
/// surface that is not metal reflects (0.5 is Unreal's usual), `metallic` 1 for bare metal, `variation` how far each
/// voxel's roughness strays from the others' (up to half of it either way), `facets` how far each voxel's face tilts
/// at random (1 about 30 degrees), so voxels catch the light one by one: rough rock, glinting metal and crystal.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Surface {
    pub roughness: f32,
    pub specular: f32,
    pub metallic: f32,
    pub variation: f32,
    pub facets: f32,
}

impl Surface {
    /// What a block without a `surface` takes: rough and dull, like most ground and rock.
    pub const DEFAULT: Self = Self { roughness: 0.9, specular: 0.35, metallic: 0.0, variation: 0.0, facets: 0.0 };

    /// The surface of one voxel: its roughness moved by `variation`, by `pick` (0 to 1, the voxel's own random value).
    pub fn varied(self, pick: f32) -> Self {
        Self { roughness: (self.roughness + (pick - 0.5) * self.variation).clamp(0.0, 1.0), ..self }
    }

    /// Roughness, specular, metallic and facets as 0 to 255.
    pub fn bytes(self) -> [u8; 4] {
        [self.roughness, self.specular, self.metallic, self.facets].map(|value| (value.clamp(0.0, 1.0) * 255.0).round() as u8)
    }
}

/// A surface preset as written in its file in `definitions/surfaces/`: what it leaves out stays `Surface::DEFAULT`.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct PresetFile {
    id: ContentId,
    #[serde(default)]
    roughness: Option<f32>,
    #[serde(default)]
    specular: Option<f32>,
    #[serde(default)]
    metallic: Option<f32>,
    #[serde(default)]
    variation: Option<f32>,
    #[serde(default)]
    facets: Option<f32>,
}

/// The values a surface gives, each optional.
struct Values {
    roughness: Option<f32>,
    specular: Option<f32>,
    metallic: Option<f32>,
    variation: Option<f32>,
    facets: Option<f32>,
}

/// A named surface many blocks share, such as `voxeltech:rock`.
pub struct SurfacePreset {
    pub id: ContentId,
    pub surface: Surface,
}

/// Reads one preset file.
pub(crate) fn parse_preset(text: &str) -> Result<SurfacePreset, String> {
    let file: PresetFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
    let values = Values { roughness: file.roughness, specular: file.specular, metallic: file.metallic, variation: file.variation, facets: file.facets };
    Ok(SurfacePreset { id: file.id, surface: values.over(Surface::DEFAULT)? })
}

/// A block's, a variant's or a color's `surface` as written: a preset's ID, or values over an optional `preset`.
pub(crate) enum SurfaceFile {
    Preset(String),
    Own(OwnSurface),
}

/// Values written out, over a preset when it names one (else over the surface under it), with some colors apart.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct OwnSurface {
    #[serde(default)]
    preset: Option<String>,
    #[serde(default)]
    roughness: Option<f32>,
    #[serde(default)]
    specular: Option<f32>,
    #[serde(default)]
    metallic: Option<f32>,
    #[serde(default)]
    variation: Option<f32>,
    #[serde(default)]
    facets: Option<f32>,
    /// Model or details colors whose voxels take light their own way.
    #[serde(default)]
    colors: BTreeMap<String, SurfaceFile>,
}

impl<'de> Deserialize<'de> for SurfaceFile {
    fn deserialize<D: serde::Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        match serde_json::Value::deserialize(deserializer)? {
            serde_json::Value::String(id) => Ok(Self::Preset(id)),
            value @ serde_json::Value::Object(_) => serde_json::from_value(value).map(Self::Own).map_err(serde::de::Error::custom),
            _ => Err(serde::de::Error::custom("a surface is a preset's ID (\"voxeltech:rock\") or an object of values")),
        }
    }
}

/// A variant's surfaces: one for all its voxels, and some colors' own.
#[derive(Clone, Debug, PartialEq)]
pub struct Surfaces {
    pub base: Surface,
    pub colors: Vec<(Rgb, Surface)>,
}

impl Default for Surfaces {
    fn default() -> Self {
        Self { base: Surface::DEFAULT, colors: Vec::new() }
    }
}

impl Surfaces {
    /// The surface of the voxels of `color`.
    pub fn of(&self, color: Rgb) -> Surface {
        self.colors.iter().find(|(own, _)| *own == color).map_or(self.base, |&(_, surface)| surface)
    }
}

/// What checking a surface reads: the presets, and the colors it may name (the model's, then the details').
pub(crate) struct SurfaceNames<'a> {
    pub presets: &'a BTreeMap<ContentId, SurfacePreset>,
    pub palette: &'a Palette,
    pub details: Option<&'a DetailsDefinition>,
}

impl SurfaceFile {
    /// Checks the surface on top of `under` (the block's, for a variant): its preset or values replace `under`'s
    /// (values it leaves out stay its preset's, else `under`'s), its colors add to `under`'s and replace any of the
    /// same color. A color's own surface is likewise over its preset, else over the block's.
    pub(crate) fn check(&self, under: &Surfaces, names: &SurfaceNames) -> Result<Surfaces, String> {
        let base = self.resolve(under.base, names).map_err(|message| format!("'surface': {message}"))?;
        let mut colors = under.colors.clone();
        if let Self::Own(own) = self {
            for (name, spec) in &own.colors {
                let color = names
                    .palette
                    .rgb(name)
                    .or_else(|| names.details.and_then(|details| details.color(name)))
                    .ok_or_else(|| format!("'surface': '{name}' is not one of the model's or the details' colors"))?;
                if matches!(spec, Self::Own(inner) if !inner.colors.is_empty()) {
                    return Err(format!("'surface': '{name}': a color's surface has no 'colors' of its own"));
                }
                let surface = spec.resolve(base, names).map_err(|message| format!("'surface': '{name}': {message}"))?;
                colors.retain(|(other, _)| *other != color);
                colors.push((color, surface));
            }
        }
        Ok(Surfaces { base, colors })
    }

    /// The one surface it gives over `under`, without its colors.
    fn resolve(&self, under: Surface, names: &SurfaceNames) -> Result<Surface, String> {
        let preset = |id: &str| {
            names.presets.get(id).map(|preset| preset.surface).ok_or_else(|| {
                let known: Vec<String> = names.presets.keys().map(ToString::to_string).collect();
                format!("there is no surface preset '{id}', known: {}", known.join(", "))
            })
        };
        match self {
            Self::Preset(id) => preset(id),
            Self::Own(own) => {
                let start = own.preset.as_deref().map(preset).transpose()?.unwrap_or(under);
                let values = Values { roughness: own.roughness, specular: own.specular, metallic: own.metallic, variation: own.variation, facets: own.facets };
                values.over(start)
            }
        }
    }
}

impl Values {
    /// `under` with the values given, each checked to lie from 0 to 1.
    fn over(&self, under: Surface) -> Result<Surface, String> {
        let pick = |name: &str, value: Option<f32>, otherwise: f32| match value {
            Some(value) if !(0.0..=1.0).contains(&value) => Err(format!("'{name}' must be from 0 to 1, found {value}")),
            Some(value) => Ok(value),
            None => Ok(otherwise),
        };
        Ok(Surface {
            roughness: pick("roughness", self.roughness, under.roughness)?,
            specular: pick("specular", self.specular, under.specular)?,
            metallic: pick("metallic", self.metallic, under.metallic)?,
            variation: pick("variation", self.variation, under.variation)?,
            facets: pick("facets", self.facets, under.facets)?,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const STONE: Rgb = [0x80, 0x80, 0x80];
    const GOLD: Rgb = [0xe0, 0xb0, 0x00];

    fn palette() -> Palette {
        Palette::empty().with(&BTreeMap::from([("stone".to_string(), "#808080".to_string()), ("gold".to_string(), "#e0b000".to_string())])).unwrap()
    }

    fn presets() -> BTreeMap<ContentId, SurfacePreset> {
        [r#"{ "id": "voxeltech:rock", "roughness": 0.88, "facets": 0.35 }"#, r#"{ "id": "voxeltech:metal_ore", "roughness": 0.3, "metallic": 1, "facets": 0.7 }"#]
            .map(|text| parse_preset(text).unwrap())
            .into_iter()
            .map(|preset| (preset.id.clone(), preset))
            .collect()
    }

    fn check(text: &str, under: &Surfaces) -> Result<Surfaces, String> {
        let presets = presets();
        let palette = palette();
        let file: SurfaceFile = serde_json::from_str(text).map_err(|err| err.to_string())?;
        file.check(under, &SurfaceNames { presets: &presets, palette: &palette, details: None })
    }

    #[test]
    fn a_preset_names_the_whole_block() {
        let surfaces = check(r#""voxeltech:rock""#, &Surfaces::default()).unwrap();
        assert_eq!(surfaces.base, Surface { roughness: 0.88, facets: 0.35, ..Surface::DEFAULT });
    }

    #[test]
    fn colors_take_their_preset_or_else_their_block() {
        let surfaces = check(r#"{ "preset": "voxeltech:rock", "colors": { "gold": "voxeltech:metal_ore", "stone": { "variation": 0.2 } } }"#, &Surfaces::default()).unwrap();
        assert_eq!(surfaces.of(GOLD), Surface { roughness: 0.3, metallic: 1.0, facets: 0.7, ..Surface::DEFAULT });
        assert_eq!(surfaces.of(STONE), Surface { variation: 0.2, ..surfaces.base });
    }

    #[test]
    fn values_go_over_their_preset() {
        let surfaces = check(r#"{ "preset": "voxeltech:metal_ore", "roughness": 0.5 }"#, &Surfaces::default()).unwrap();
        assert_eq!(surfaces.base, Surface { roughness: 0.5, metallic: 1.0, facets: 0.7, ..Surface::DEFAULT });
    }

    #[test]
    fn a_variant_changes_its_block_on_top() {
        let block = check(r#"{ "preset": "voxeltech:rock", "colors": { "gold": { "roughness": 0.3 } } }"#, &Surfaces::default()).unwrap();
        let variant = check(r#"{ "specular": 0.2, "colors": { "gold": "voxeltech:metal_ore" } }"#, &block).unwrap();
        assert_eq!(variant.base, Surface { specular: 0.2, ..block.base });
        assert_eq!(variant.of(GOLD).metallic, 1.0);
        assert_eq!(variant.colors.len(), 1, "the variant's gold replaces the block's");
    }

    #[test]
    fn a_voxel_varies_within_its_variation() {
        let surface = Surface { roughness: 0.5, variation: 0.2, ..Surface::DEFAULT };
        assert!((surface.varied(0.0).roughness - 0.4).abs() < 1e-6 && (surface.varied(1.0).roughness - 0.6).abs() < 1e-6);
        assert_eq!(Surface::DEFAULT.varied(0.9), Surface::DEFAULT);
    }

    #[test]
    fn bad_values_names_and_presets_are_refused() {
        assert!(check(r#"{ "roughness": 1.5 }"#, &Surfaces::default()).unwrap_err().contains("from 0 to 1"));
        assert!(check(r#"{ "colors": { "silver": "voxeltech:metal_ore" } }"#, &Surfaces::default()).unwrap_err().contains("'silver'"));
        assert!(check(r#""voxeltech:marble""#, &Surfaces::default()).unwrap_err().contains("no surface preset 'voxeltech:marble'"));
        assert!(check(r#"{ "colors": { "gold": { "colors": {} } } }"#, &Surfaces::default()).is_ok(), "an empty inner colors is harmless");
        assert!(check(r#"{ "colors": { "gold": { "colors": { "stone": "voxeltech:rock" } } } }"#, &Surfaces::default()).unwrap_err().contains("no 'colors'"));
        assert!(check(r#"{ "gloss": 1 }"#, &Surfaces::default()).unwrap_err().contains("gloss"));
        assert!(check("12", &Surfaces::default()).unwrap_err().contains("preset's ID"));
        assert!(parse_preset(r#"{ "id": "voxeltech:rock", "colors": {} }"#).is_err(), "a preset has no colors");
    }
}
