//! Landforms: shapes the ground takes in some regions of a world, on top of
//! its terrain, such as terraced mesas, spire fields, canyons, volcanoes,
//! dunes, sea cliffs, fjords, atolls and sinkholes. Each one stands in blotches
//! of its own noise, within a climate, inland, on the coast or in shallow seas
//! (its region's `place`). Where two regional landforms meet, only the stronger
//! shapes the ground, with the weaker one's strength taken off, so one hands
//! over to the other smoothly instead of stacking. Lone landforms (volcanoes)
//! stand on top of whatever is there. Every column works its landforms out alone,
//! from the seed and its position (Rule 4), so they cost nothing up front
//! however big the world is.
//!
//! A new kind of landform is one `LandformShape` variant in `content`, one
//! file here with its `LandformKind`, and one line in `LandformEntry::new`.

mod atolls;
mod canyons;
mod dunes;
mod fjords;
mod sea_cliffs;
mod sinkholes;
mod spires;
mod terraces;
mod volcanoes;

use std::cell::OnceCell;

use content::{Climate, Content, ContentId, LandformShape, RegionPlace, Rgb};

use super::biomes::sea_level_climate;
use super::noise::{fractal_2d, noise_level, smoothstep};

/// How soft a region's edge is, in the region noise's units.
const EDGE: f64 = 0.06;
/// Climate limits soften over this much temperature or humidity.
const CLIMATE_EDGE: f64 = 0.04;
/// Inland landforms fade in from the coast across this continentalness, so the sea keeps its beaches.
const INLAND: [f64; 2] = [0.03, 0.12];
/// Coast landforms fade in from the sea across the first continentalness, and out inland across the second.
const COAST_IN: [f64; 2] = [-0.12, -0.04];
const COAST_OUT: [f64; 2] = [0.1, 0.22];
/// Sea landforms fade in from the coast across the first (shallow water), and out toward the deep ocean across the second.
const SEA_IN: [f64; 2] = [-0.02, -0.06];
const SEA_OUT: [f64; 2] = [-0.4, -0.28];
/// The first noise stream of landforms; each takes `STREAMS` from its ID's hash. The
/// region's noise uses the first few; each kind starts its own at 8.
const FIRST_STREAM: u64 = 10_000;
const STREAMS: u64 = 64;

/// The landform that shows most at a column, for picking biomes.
#[derive(Clone, Copy)]
pub struct LandformAt {
    /// Index into the world's landforms.
    pub index: usize,
    /// How strongly it shapes the column, from 0 (not at all) to 1.
    pub strength: f64,
}

/// How much of a landform to shape: all of it, or only what a coarse map
/// (the river map's 256-block cells) can see, without narrow cuts.
#[derive(Clone, Copy, PartialEq)]
pub enum Detail {
    Full,
    Coarse,
}

/// One kind of landform shape.
trait LandformKind: Send + Sync {
    /// How strongly the landform holds `at`, from 0 to 1: by default, as
    /// strongly as its region does. `region` tells how strongly its region holds any place.
    fn presence(&self, _seed: u64, _stream: u64, _at: (f64, f64), region: &Region) -> f64 {
        region.here()
    }

    /// The ground at `at` after the landform, from the ground before it
    /// (blocks above sea level), shaped with `strength` from 0 (not at all) to 1.
    fn shape(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, strength: f64, region: &Region) -> f64;

    /// Whether it stands alone on top of other landforms (a volcano) instead of
    /// taking turns with them by region.
    fn stands_alone(&self) -> bool {
        false
    }
}

/// How strongly one landform's region holds places, from 0 (outside) to 1 (inside).
struct Region<'a> {
    entry: &'a LandformEntry,
    seed: u64,
    climate_scale: f64,
    at: (f64, f64),
    /// The column's sea-level temperature and humidity, worked out once for every landform.
    climate: &'a OnceCell<(f64, f64)>,
    continentalness: f64,
    continentalness_at: &'a dyn Fn(f64, f64) -> f64,
    detail: Detail,
}

struct LandformEntry {
    name: String,
    map_color: Rgb,
    stream: u64,
    size: f64,
    threshold: f64,
    place: RegionPlace,
    temperature: [f64; 2],
    humidity: [f64; 2],
    kind: Box<dyn LandformKind>,
}

pub struct LandformPlan {
    entries: Vec<LandformEntry>,
    climate_scale: f64,
}

impl LandformPlan {
    pub fn new(ids: &[ContentId], climate: &Climate, content: &Content) -> Result<Self, String> {
        let entries = ids.iter().map(|id| LandformEntry::new(id, content)).collect::<Result<_, _>>()?;
        Ok(Self { entries, climate_scale: f64::from(climate.scale) })
    }

    /// Every landform's name and map color, in the order `LandformAt::index` counts.
    pub fn names_and_colors(&self) -> impl Iterator<Item = (&str, Rgb)> {
        self.entries.iter().map(|entry| (entry.name.as_str(), entry.map_color))
    }

    /// The ground at `(x, z)` after its landforms, and the one that shapes it
    /// most. Of the regional landforms only the strongest shapes it, with a
    /// strength of its presence less the next strongest one's, so where two
    /// meet the ground eases back to the terrain between them; lone ones
    /// (volcanoes) then stand on top with their own presence. `continentalness`
    /// is the column's and a function giving it anywhere (a volcano checks its
    /// own center).
    pub fn apply(
        &self,
        seed: u64,
        at: (f64, f64),
        ground: f64,
        (continentalness, continentalness_at): (f64, &dyn Fn(f64, f64) -> f64),
        detail: Detail,
    ) -> (f64, Option<LandformAt>) {
        let climate = OnceCell::new();
        let region = |entry| Region { entry, seed, climate_scale: self.climate_scale, at, climate: &climate, continentalness, continentalness_at, detail };
        let (mut first, mut second): ((usize, f64), f64) = ((0, 0.0), 0.0);
        for (index, entry) in self.entries.iter().enumerate().filter(|(_, entry)| !entry.kind.stands_alone()) {
            let presence = entry.kind.presence(seed, entry.stream, at, &region(entry));
            if presence > first.1 {
                second = first.1;
                first = (index, presence);
            } else {
                second = second.max(presence);
            }
        }
        let (index, strength) = (first.0, first.1 - second);
        let mut ground = ground;
        let mut strongest = None;
        if strength > 0.0 {
            let entry = &self.entries[index];
            ground = entry.kind.shape(seed, entry.stream, at, ground, strength, &region(entry));
            strongest = Some(LandformAt { index, strength });
        }
        for (index, entry) in self.entries.iter().enumerate().filter(|(_, entry)| entry.kind.stands_alone()) {
            let presence = entry.kind.presence(seed, entry.stream, at, &region(entry));
            if presence > 0.0 {
                ground = entry.kind.shape(seed, entry.stream, at, ground, presence, &region(entry));
                strongest = Some(strongest.filter(|landform: &LandformAt| landform.strength >= presence).unwrap_or(LandformAt { index, strength: presence }));
            }
        }
        (ground, strongest)
    }
}

impl LandformEntry {
    fn new(id: &ContentId, content: &Content) -> Result<Self, String> {
        let landform = content.landform(id.as_str()).ok_or_else(|| format!("no landform '{id}'"))?;
        let kind: Box<dyn LandformKind> = match &landform.shape {
            LandformShape::Terraces(shape) => Box::new(terraces::Terraces::new(shape)),
            LandformShape::Spires(shape) => Box::new(spires::Spires::new(shape)),
            LandformShape::Canyons(shape) => Box::new(canyons::Canyons::new(shape)),
            LandformShape::Volcanoes(shape) => Box::new(volcanoes::Volcanoes::new(shape)),
            LandformShape::Dunes(shape) => Box::new(dunes::Dunes::new(shape)),
            LandformShape::SeaCliffs(shape) => Box::new(sea_cliffs::SeaCliffs::new(shape)),
            LandformShape::Fjords(shape) => Box::new(fjords::Fjords::new(shape)),
            LandformShape::Atolls(shape) => Box::new(atolls::Atolls::new(shape)),
            LandformShape::Sinkholes(shape) => Box::new(sinkholes::Sinkholes::new(shape)),
        };
        let range = |[low, high]: [f32; 2]| [f64::from(low), f64::from(high)];
        Ok(Self {
            name: landform.name.clone(),
            map_color: landform.map_rgb(),
            stream: FIRST_STREAM + (id_hash(id.as_str()) % 100_000) * STREAMS,
            size: f64::from(landform.region.size),
            threshold: noise_level(f64::from(landform.region.amount)),
            place: landform.region.place,
            temperature: range(landform.climate.temperature),
            humidity: range(landform.climate.humidity),
            kind,
        })
    }
}

impl Region<'_> {
    /// Whether the column's climate fits the landform at all (cheap: the climate is shared).
    fn climate_fits(&self) -> bool {
        let (temperature, humidity) = *self.climate.get_or_init(|| sea_level_climate(self.seed, self.climate_scale, self.at.0, self.at.1));
        self.entry.fits(temperature, humidity) > 0.0
    }

    /// How strongly the region holds the column being shaped: its climate first
    /// (worked out once for every landform there), then the region's noise.
    fn here(&self) -> f64 {
        let (temperature, humidity) = *self.climate.get_or_init(|| sea_level_climate(self.seed, self.climate_scale, self.at.0, self.at.1));
        let climate = self.entry.fits(temperature, humidity);
        if climate <= 0.0 {
            return 0.0;
        }
        climate * self.noise(self.at) * self.entry.place_weight(self.continentalness)
    }

    /// How strongly the region holds another place: the region's noise first
    /// (cheap, and zero almost everywhere), then its climate, and the coast last
    /// (the continentalness elsewhere costs the most).
    fn at(&self, x: f64, z: f64) -> f64 {
        let region = self.noise((x, z));
        if region <= 0.0 {
            return 0.0;
        }
        let (temperature, humidity) = sea_level_climate(self.seed, self.climate_scale, x, z);
        let climate = self.entry.fits(temperature, humidity);
        if climate <= 0.0 {
            return 0.0;
        }
        region * climate * self.entry.place_weight((self.continentalness_at)(x, z))
    }

    /// Whether only what a coarse map sees is wanted (no narrow cuts).
    fn coarse(&self) -> bool {
        self.detail == Detail::Coarse
    }

    /// The region's own noise, from 0 outside its blotches to 1 inside.
    fn noise(&self, (x, z): (f64, f64)) -> f64 {
        let entry = self.entry;
        let noise = fractal_2d(self.seed, entry.stream, x / entry.size, z / entry.size, 3);
        smoothstep(entry.threshold - EDGE, entry.threshold + EDGE, noise)
    }
}

impl LandformEntry {
    /// How well a temperature and humidity fit its climate, from 0 to 1.
    fn fits(&self, temperature: f64, humidity: f64) -> f64 {
        fits(temperature, self.temperature) * fits(humidity, self.humidity)
    }

    /// How much its kind of ground a continentalness is, from 0 to 1.
    fn place_weight(&self, continentalness: f64) -> f64 {
        let band = |[low, high]: [f64; 2]| smoothstep(low, high, continentalness);
        match self.place {
            RegionPlace::Inland => band(INLAND),
            RegionPlace::Coast => band(COAST_IN) * (1.0 - band(COAST_OUT)),
            RegionPlace::Sea => band(SEA_IN) * band(SEA_OUT),
        }
    }
}

/// 1 inside `[low, high]`, fading to 0 just outside; an end at 0 or 1 is open.
fn fits(value: f64, [low, high]: [f64; 2]) -> f64 {
    let above_low = if low <= 0.0 { 1.0 } else { smoothstep(low - CLIMATE_EDGE, low + CLIMATE_EDGE, value) };
    let below_high = if high >= 1.0 { 1.0 } else { 1.0 - smoothstep(high - CLIMATE_EDGE, high + CLIMATE_EDGE, value) };
    above_low * below_high
}

/// A stable number for an ID (FNV-1a), so a landform keeps its noise when the world's list changes.
fn id_hash(id: &str) -> u64 {
    id.bytes().fold(0xcbf2_9ce4_8422_2325, |hash, byte| (hash ^ u64::from(byte)).wrapping_mul(0x0100_0000_01b3))
}

/// The point a roll (0 to 1) lands on between `low` and `high`.
fn span(roll: f64, [low, high]: [u32; 2]) -> f64 {
    f64::from(low) + roll * f64::from(high - low)
}
