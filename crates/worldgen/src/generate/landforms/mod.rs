//! Landforms: shapes the ground takes in some regions of a world, on top of
//! its terrain, such as terraced mesas, spire fields, canyons, volcanoes,
//! dunes, sea cliffs, fjords, atolls and sinkholes. Each one stands in blotches
//! of its own noise, within a climate, inland, on the coast or in shallow seas
//! (its region's `place`). Where two regional landforms meet, only the stronger
//! shapes the ground, with the weaker one's strength taken off, so one hands
//! over to the other smoothly instead of stacking. Then towers, pits, cones and
//! rings stand on top of whatever won there (spire fields, sinkholes, and the
//! lone volcanoes and atolls, which take no part in the regional pick), each
//! decided at its own center so it stands whole. Every column works its landforms out alone,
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

use content::{Climate, Content, ContentId, LandformShape, RegionPlace, Rgb, stable_hash};

use super::biomes::{CLIMATE_JITTER, sea_level_climate};
use super::noise::{fractal_2d, noise_level, smoothstep};
use super::random::roll;
use super::fluids::FluidSurface;
use super::Palette;

/// How soft a region's edge is, in the region noise's units.
const EDGE: f64 = 0.06;
/// Climate limits soften over this much temperature or humidity.
const CLIMATE_EDGE: f64 = 0.04;
/// How far apart the climate of two columns of one tower can be: the jitter both ways, plus the broad
/// fields' drift across the widest tower, which is `TOWER_DRIFT` over the climate's scale (0.067 at 6000,
/// where the worst seen is 0.04).
const ACROSS_A_TOWER: f64 = 2.0 * CLIMATE_JITTER;
const TOWER_DRIFT: f64 = 400.0;
/// Inland landforms fade in from the coast across this continentalness, so the sea keeps its beaches.
const INLAND: [f64; 2] = [0.03, 0.12];
/// Coast landforms fade in from the sea across the first continentalness, and out inland across the second.
const COAST_IN: [f64; 2] = [-0.12, -0.04];
const COAST_OUT: [f64; 2] = [0.1, 0.22];
/// Sea landforms fade in from the coast across the first (shallow water), and out toward the deep ocean across the second.
const SEA_IN: [f64; 2] = [-0.02, -0.06];
const SEA_OUT: [f64; 2] = [-0.4, -0.28];
/// A lone landform (a volcano, an atoll) needs its region this strongly at its center to stand.
const STANDS: f64 = 0.5;
/// A stream past the region's own noise, for lone landforms' sites.
const SITES: u64 = 8;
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

pub struct LandformColumn {
    pub ground: f64,
    pub landform: Option<LandformAt>,
    pub(super) fluid: Option<FluidSurface>,
}

#[derive(Clone, Copy)]
pub struct TerrainAt<'a> {
    pub base: &'a dyn Fn(f64, f64) -> (f64, f64),
    pub continentalness: &'a dyn Fn(f64, f64) -> f64,
}

struct Overlay {
    ground: f64,
    claim: f64,
    fluid: Option<FluidSurface>,
}

impl LandformColumn {
    fn add(&mut self, index: usize, base: f64, overlay: Overlay) {
        self.ground += overlay.ground - base;
        if overlay.claim > self.landform.map_or(0.0, |landform| landform.strength) {
            self.landform = Some(LandformAt { index, strength: overlay.claim });
        }
        self.fluid = FluidSurface::higher(self.fluid, overlay.fluid);
    }
}

/// One kind of landform shape. `region` tells how strongly its region holds any place.
trait LandformKind: Send + Sync {
    /// The ground at `at` where the landform wins the regional pick, from the
    /// ground before it (blocks above sea level), shaped with `strength` from 0
    /// (not at all) to 1.
    fn shape(&self, _seed: u64, _stream: u64, _at: (f64, f64), ground: f64, _strength: f64, _region: &Region) -> f64 {
        ground
    }

    /// What it stands on top of the column after the regional pick, whatever won
    /// there (towers, pits, cones, rings): the ground after them, and how strongly
    /// they claim the column for the landform's biomes, from 0 to 1.
    fn on_top(&self, _seed: u64, _stream: u64, _at: (f64, f64), ground: f64, _region: &Region) -> Overlay {
        Overlay { ground, claim: 0.0, fluid: None }
    }

    /// Whether it only stands on top (a volcano), taking no part in the regional pick.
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
    /// The most the world's rolling hills add anywhere, in blocks.
    hill_height: f64,
    continentalness: f64,
    continentalness_at: &'a dyn Fn(f64, f64) -> f64,
    /// Regional ground at a site's center, without standing cones or towers.
    ground_at: &'a dyn Fn(f64, f64) -> f64,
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
    hill_height: f64,
}

impl LandformPlan {
    /// The world's landforms; `hill_height` is the most its rolling hills add, which a tower must clear to claim its columns.
    pub fn new(ids: &[ContentId], climate: &Climate, hill_height: f64, content: &Content, palette: &Palette) -> Result<Self, String> {
        let entries = ids.iter().map(|id| LandformEntry::new(id, content, palette)).collect::<Result<_, _>>()?;
        Ok(Self { entries, climate_scale: f64::from(climate.scale), hill_height })
    }

    /// Every landform's name and map color, in the order `LandformAt::index` counts.
    pub fn names_and_colors(&self) -> impl Iterator<Item = (&str, Rgb)> {
        self.entries.iter().map(|entry| (entry.name.as_str(), entry.map_color))
    }

    /// The ground at `(x, z)` after its landforms, and the one that shapes it
    /// most. Of the regional landforms only the one whose region holds it most
    /// shapes it, with a strength of that hold less the next one's, so where two
    /// meet the ground eases back to the terrain between them; then every
    /// landform stands its towers, pits, cones and rings on top. `continentalness`
    /// is the column's and a function giving it anywhere (a volcano checks its
    /// own center).
    pub fn apply(
        &self,
        seed: u64,
        at: (f64, f64),
        terrain: (f64, f64),
        terrain_at: TerrainAt<'_>,
        detail: Detail,
    ) -> LandformColumn {
        self.sample(seed, at, terrain, terrain_at, detail, true)
    }

    /// Site anchors stop after regional shapes. This bounds sampling at two layers and
    /// gives coarse drainage and detailed columns the same volcano foot and crater.
    fn sample(&self, seed: u64, at: (f64, f64), (ground, continentalness): (f64, f64), terrain_at: TerrainAt<'_>, detail: Detail, standing: bool) -> LandformColumn {
        let ground_at = |x, z| self.sample(seed, (x, z), (terrain_at.base)(x, z), terrain_at, Detail::Coarse, false).ground;
        let climate = OnceCell::new();
        let region = |entry| Region {
            entry,
            seed,
            climate_scale: self.climate_scale,
            at,
            climate: &climate,
            hill_height: self.hill_height,
            continentalness,
            continentalness_at: terrain_at.continentalness,
            ground_at: &ground_at,
            detail,
        };
        let (index, strength) = self.regional_pick(&region);
        let mut column = LandformColumn { ground, landform: None, fluid: None };
        if strength > 0.0 {
            let entry = &self.entries[index];
            column.ground = entry.kind.shape(seed, entry.stream, at, ground, strength, &region(entry));
            column.landform = Some(LandformAt { index, strength });
        }
        if !standing {
            return column;
        }
        let base = column.ground;
        for (index, entry) in self.entries.iter().enumerate() {
            column.add(index, base, entry.kind.on_top(seed, entry.stream, at, base, &region(entry)));
        }
        column
    }

    fn regional_pick<'a>(&'a self, region: &impl Fn(&'a LandformEntry) -> Region<'a>) -> (usize, f64) {
        let (mut first, mut second): ((usize, f64), f64) = ((0, 0.0), 0.0);
        for (index, entry) in self.entries.iter().enumerate().filter(|(_, entry)| !entry.kind.stands_alone()) {
            let presence = region(entry).here();
            if presence > first.1 {
                second = first.1;
                first = (index, presence);
            } else {
                second = second.max(presence);
            }
        }
        (first.0, first.1 - second)
    }
}

impl LandformEntry {
    fn new(id: &ContentId, content: &Content, palette: &Palette) -> Result<Self, String> {
        let landform = content.landform(id.as_str()).ok_or_else(|| format!("no landform '{id}'"))?;
        let kind: Box<dyn LandformKind> = match &landform.shape {
            LandformShape::Terraces(shape) => Box::new(terraces::Terraces::new(shape)),
            LandformShape::Spires(shape) => Box::new(spires::Spires::new(shape)),
            LandformShape::Canyons(shape) => Box::new(canyons::Canyons::new(shape)),
            LandformShape::Volcanoes(shape) => Box::new(volcanoes::Volcanoes::new(shape, content, palette)?),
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
            // A stable number for the ID, so a landform keeps its noise when the world's list changes.
            stream: FIRST_STREAM + (stable_hash(id.as_str().bytes()) % 100_000) * STREAMS,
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
    /// Whether the column's climate comes near enough the landform's for a
    /// tower standing in it nearby to reach the column (cheap: the climate is shared).
    fn climate_near(&self) -> bool {
        let (temperature, humidity) = *self.climate.get_or_init(|| sea_level_climate(self.seed, self.climate_scale, self.at.0, self.at.1));
        let margin = CLIMATE_EDGE + ACROSS_A_TOWER + TOWER_DRIFT / self.climate_scale;
        // An end at 0 or 1 is open, as in `fits`.
        let near = |value: f64, [low, high]: [f64; 2]| (low <= 0.0 || value > low - margin) && (high >= 1.0 || value < high + margin);
        near(temperature, self.entry.temperature) && near(humidity, self.entry.humidity)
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

/// One standing site of a lone landform (a volcano, an atoll) near a column.
struct Site {
    center: (f64, f64),
    radius: f64,
    /// How far the column is from the site's center, and which way.
    distance: f64,
    toward: (f64, f64),
    /// A roll of the site's own (0 to 1), for its height or its look.
    roll: f64,
}

/// The sites standing in the squares around `(x, z)`, at most one in each
/// square `spacing` wide, `radius` wide, whose radius plus `reach` gets to the
/// column. Whether a site stands is decided at its center, so it stands whole.
fn standing_sites<'a>(
    seed: u64,
    stream: u64,
    (x, z): (f64, f64),
    spacing: f64,
    radius: [u32; 2],
    reach: f64,
    region: &'a Region,
) -> impl Iterator<Item = Site> + 'a {
    let (cell_x, cell_z) = ((x / spacing).floor() as i64, (z / spacing).floor() as i64);
    (-1..=1).flat_map(move |dz| (-1..=1).map(move |dx| (cell_x + dx, cell_z + dz))).filter_map(move |(cx, cz)| {
        let pick = |n: i64| roll(seed, stream + SITES, cx, cz, n);
        let center = ((cx as f64 + pick(0)) * spacing, (cz as f64 + pick(1)) * spacing);
        let radius = span(pick(2), radius);
        let toward = (x - center.0, z - center.1);
        let distance = toward.0.hypot(toward.1);
        // The cheap distance test first; the region at the center costs noise.
        (distance < radius + reach && region.at(center.0, center.1) >= STANDS).then(|| Site { center, radius, distance, toward, roll: pick(3) })
    })
}

/// The point a roll (0 to 1) lands on between `low` and `high`.
fn span(roll: f64, [low, high]: [u32; 2]) -> f64 {
    f64::from(low) + roll * f64::from(high - low)
}
