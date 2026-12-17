//! Volcanoes: lone cones with a crater, at most one in each square of the
//! grid. Whether a cone stands is decided at its center, so a cone is never cut
//! in half by its region's edge; its biome covers the cone itself. A cone
//! stands alone, on top of whatever other landform is there (a mesa).

use content::{Content, VolcanoLava, VolcanoShape};

use super::{LandformKind, Overlay, Region, Site, span, standing_sites};
use crate::generate::Palette;
use crate::generate::fluids::{FluidMaterial, FluidSurface};
use crate::generate::noise::smoothstep;
use crate::generate::random::roll;

/// How concave the flanks are: higher is steeper near the top.
const FLANK: f64 = 1.6;
/// The crater floor's height, as a share of the rim's.
const CRATER_FLOOR: f64 = 0.55;
const LAVA: u64 = 18;

pub struct Volcanoes {
    spacing: f64,
    radius: [u32; 2],
    height: [u32; 2],
    crater: f64,
    lava: Option<Lava>,
}

struct Lava {
    material: FluidMaterial,
    fill: [f64; 2],
    overflow_chance: f64,
    flow_width: [u32; 2],
}

enum LavaLevel {
    Pool(f64),
    Overflow { level: f64, angle: f64, width: f64 },
}

impl Lava {
    fn new(shape: &VolcanoLava, content: &Content, palette: &Palette) -> Result<Self, String> {
        Ok(Self {
            material: FluidMaterial::new(shape.fluid.as_str(), content, palette)?,
            fill: shape.fill.map(f64::from),
            overflow_chance: f64::from(shape.overflow_chance),
            flow_width: shape.flow_width,
        })
    }

    fn level(&self, seed: u64, stream: u64, center: (f64, f64), floor: f64, rim: f64) -> LavaLevel {
        let pick = |n| roll(seed, stream + LAVA, center.0.floor() as i64, center.1.floor() as i64, n);
        if pick(0) < self.overflow_chance {
            return LavaLevel::Overflow { level: rim - 1.0, angle: pick(2) * std::f64::consts::TAU, width: span(pick(3), self.flow_width) / 2.0 };
        }
        let fill = self.fill[0] + pick(1) * (self.fill[1] - self.fill[0]);
        LavaLevel::Pool(floor + (rim - floor) * fill)
    }
}

impl Volcanoes {
    pub fn new(shape: &VolcanoShape, content: &Content, palette: &Palette) -> Result<Self, String> {
        Ok(Self {
            spacing: f64::from(shape.spacing), radius: shape.radius, height: shape.height, crater: f64::from(shape.crater),
            lava: shape.lava.as_ref().map(|lava| Lava::new(lava, content, palette)).transpose()?,
        })
    }

    /// A cone's height above its foot, `distance` blocks from its center.
    fn cone(&self, height: f64, radius: f64, distance: f64) -> f64 {
        let flank = |distance: f64| height * (1.0 - distance / radius).max(0.0).powf(FLANK);
        let crater = self.crater * radius;
        if distance >= crater {
            return flank(distance);
        }
        let rim = flank(crater);
        rim * (CRATER_FLOOR + (1.0 - CRATER_FLOOR) * (distance / crater).powi(3))
    }

    fn at_site(&self, seed: u64, stream: u64, base: f64, region: &Region, site: &Site) -> Overlay {
        let center = site.center;
        let anchor = self.lava.as_ref().map_or(base, |_| (region.ground_at)(center.0, center.1));
        let height = span(site.roll, self.height);
        let foot = smoothstep(site.radius, site.radius * 0.8, site.distance);
        let ground = base + (anchor + self.cone(height, site.radius, site.distance) - base) * foot;
        let mut overlay = Overlay { ground, claim: foot, fluid: None };
        if let Some(lava) = &self.lava {
            let rim = anchor + self.cone(height, site.radius, self.crater * site.radius);
            let floor = anchor + (rim - anchor) * CRATER_FLOOR;
            let level = lava.level(seed, stream, center, floor, rim);
            overlay.fluid = self.fill_crater(site, (anchor, height), lava, level, &mut overlay.ground);
        }
        overlay
    }

    fn fill_crater(&self, site: &Site, (anchor, height): (f64, f64), lava: &Lava, mode: LavaLevel, ground: &mut f64) -> Option<FluidSurface> {
        let crater = self.crater * site.radius;
        match mode {
            LavaLevel::Pool(level) => (site.distance <= crater * 1.05).then_some(FluidSurface { level, number: lava.material.source }),
            LavaLevel::Overflow { level, angle, width } => self.overflow(site, (anchor, height), lava, (level, angle, width), ground),
        }
    }

    fn overflow(&self, site: &Site, (anchor, height): (f64, f64), lava: &Lava, (level, angle, width): (f64, f64, f64), ground: &mut f64) -> Option<FluidSurface> {
        let crater = self.crater * site.radius;
        let along = site.toward.0 * angle.cos() + site.toward.1 * angle.sin();
        let across = site.toward.1 * angle.cos() - site.toward.0 * angle.sin();
        let bend = width * 0.45 * (along / 30.0).sin() * smoothstep(crater, crater * 2.0, along);
        let width = width * smoothstep(site.radius * 0.96, site.radius * 0.82, site.distance);
        if along < crater * 0.65 || (across - bend).abs() > width {
            return (site.distance <= crater * 1.05).then_some(FluidSurface { level, number: lava.material.source });
        }
        *ground = (*ground - 2.5).min(level - 2.0);
        let upstream = anchor + self.cone(height, site.radius, (site.distance - 2.0).max(crater)) - 1.0;
        let top = level.min((*ground + 1.5).max(upstream));
        let number = if site.distance < crater { lava.material.source } else { lava.material.falling };
        Some(FluidSurface { level: top, number })
    }
}

impl LandformKind for Volcanoes {
    fn stands_alone(&self) -> bool {
        true
    }

    /// The tallest cone over the column, eased in at its foot; a cone holds
    /// its columns for its biome, all but the outer foot.
    fn on_top(&self, seed: u64, stream: u64, at: (f64, f64), ground: f64, region: &Region) -> Overlay {
        standing_sites(seed, stream, at, self.spacing, self.radius, 0.0, region)
            .map(|site| self.at_site(seed, stream, ground, region, &site))
            .max_by(|a, b| a.ground.total_cmp(&b.ground))
            .unwrap_or(Overlay { ground, claim: 0.0, fluid: None })
    }
}
