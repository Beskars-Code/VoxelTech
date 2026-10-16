//! Caves from 3D noise: huge open caverns that grow with depth, and long
//! winding tunnels where two noise surfaces cross. On some steep hillsides the
//! caves break through to the surface (cave mouths), and ravines cut narrow
//! cracks down from the surface. A pure function of the position (Rule 4), so
//! caves run across chunks without any chunk waiting.

use content::Caves;

use super::noise::{fractal_2d, fractal_3d, noise_2d, noise_3d};

const CAVERNS: u64 = 400;
const TUNNEL_A: u64 = 420;
const TUNNEL_B: u64 = 440;
const TUNNEL_WIDTH: u64 = 460;
const MOUTHS: u64 = 480;
const RAVINES: u64 = 500;
const RAVINE_MASK: u64 = 520;
const RAVINE_WARP_X: u64 = 540;
const RAVINE_WARP_Z: u64 = 560;

/// Caverns open up fully this many blocks below the ground.
const FULL_DEPTH: f64 = 80.0;
/// Caves stay this many blocks below dry ground, so the surface never collapses.
const ROOF: i32 = 6;
/// At a cave mouth, caverns open up as if this far below the ground.
const MOUTH_DEPTH: i32 = 70;
/// Size of a cave-mouth patch on a hillside, in blocks.
const MOUTH_SIZE: f64 = 60.0;

pub struct CavePlan {
    cavern_size: f64,
    cavern_amount: f64,
    tunnel_width: f64,
    tunnel_spacing: f64,
    water_margin: i32,
    lowest: i32,
    mouths: f64,
    ravine_spacing: f64,
    ravine_width: f64,
    ravine_depth: f64,
}

/// How caves meet the surface in one column.
#[derive(Clone, Copy)]
pub struct CaveColumn {
    /// The highest y a cave may reach.
    pub ceiling: i32,
    /// Everything from here up to the ground is open (a ravine); above the ground when there is none.
    pub ravine_floor: i32,
    /// Caverns open up as if at least this far below the ground (deep at a cave mouth).
    pub least_depth: i32,
}

impl CavePlan {
    pub fn new(caves: &Caves) -> Self {
        Self {
            cavern_size: f64::from(caves.cavern_size),
            cavern_amount: f64::from(caves.cavern_amount),
            tunnel_width: f64::from(caves.tunnel_width),
            tunnel_spacing: f64::from(caves.tunnel_spacing),
            water_margin: caves.water_margin as i32,
            lowest: caves.lowest as i32,
            mouths: f64::from(caves.mouths),
            ravine_spacing: f64::from(caves.ravines.spacing),
            ravine_width: f64::from(caves.ravines.width),
            ravine_depth: f64::from(caves.ravines.depth),
        }
    }

    /// How caves meet the surface in a column whose top block is at `top`.
    /// Under water caves keep their distance; on steep ground some open up.
    pub fn column(&self, seed: u64, (x, z): (f64, f64), top: i32, under_water: bool, steep: bool) -> CaveColumn {
        if under_water {
            return CaveColumn { ceiling: top - self.water_margin, ravine_floor: top + 1, least_depth: 0 };
        }
        let mouth = steep && 0.5 + 0.5 * fractal_2d(seed, MOUTHS, x / MOUTH_SIZE, z / MOUTH_SIZE, 2) > 1.0 - self.mouths;
        let cut = self.ravine_cut(seed, x, z).round() as i32;
        CaveColumn {
            ceiling: if mouth { top } else { top - ROOF },
            ravine_floor: if cut >= 2 { (top - cut + 1).max(self.lowest) } else { top + 1 },
            least_depth: if mouth { MOUTH_DEPTH } else { 0 },
        }
    }

    pub fn lowest(&self) -> i32 {
        self.lowest
    }

    /// Whether the block is open cave, given how deep under the ground it is.
    pub fn is_cave(&self, seed: u64, x: i64, y: i32, z: i64, depth: i32) -> bool {
        let (fx, fy, fz) = (x as f64, f64::from(y), z as f64);
        self.in_cavern(seed, fx, fy, fz, f64::from(depth)) || self.in_tunnel(seed, fx, fy, fz)
    }

    /// How deep a ravine cuts into the column: deepest on the ravine's middle
    /// line (where a noise surface crosses zero), none past its edges, and
    /// only where a second, broader noise lets ravines run.
    fn ravine_cut(&self, seed: u64, x: f64, z: f64) -> f64 {
        let spacing = self.ravine_spacing;
        let strength = (fractal_2d(seed, RAVINE_MASK, x / (spacing * 1.7), z / (spacing * 1.7), 2) - 0.2) * 2.5;
        if strength <= 0.0 {
            return 0.0;
        }
        // Warping the position bends the middle line, so ravines wander instead of tracing smooth arcs.
        let warp = |stream: u64| 0.2 * fractal_2d(seed, stream, x / (spacing * 0.25), z / (spacing * 0.25), 3);
        let (value, slope_x, slope_z) = noise_2d(seed, RAVINES, x / spacing + warp(RAVINE_WARP_X), z / spacing + warp(RAVINE_WARP_Z));
        // Distance to the middle line in blocks: the value over how fast it changes.
        let distance = value.abs() * spacing / slope_x.hypot(slope_z).max(0.3);
        let half_width = 0.5 * self.ravine_width * strength.min(1.0);
        let across = distance / half_width.max(0.5);
        if across >= 1.0 {
            return 0.0;
        }
        self.ravine_depth * strength.min(1.0) * (1.0 - across * across)
    }

    /// Caverns: wide and tall halls, rarer near the surface.
    fn in_cavern(&self, seed: u64, x: f64, y: f64, z: f64, depth: f64) -> bool {
        let size = self.cavern_size;
        let openness = self.cavern_amount * (depth / FULL_DEPTH).clamp(0.0, 1.0);
        let noise = fractal_3d(seed, CAVERNS, x / size, y / (size * 0.7), z / size, 3);
        noise > 1.0 - 1.35 * openness
    }

    /// Tunnels: where two noise surfaces both pass near zero, a winding tube.
    fn in_tunnel(&self, seed: u64, x: f64, y: f64, z: f64) -> bool {
        let spacing = self.tunnel_spacing;
        let a = noise_3d(seed, TUNNEL_A, x / spacing, y / (spacing * 0.6), z / spacing);
        let b = noise_3d(seed, TUNNEL_B, x / spacing, y / (spacing * 0.6), z / spacing);
        let swell = 0.75 + 0.5 * (0.5 + 0.5 * noise_3d(seed, TUNNEL_WIDTH, x / 90.0, y / 90.0, z / 90.0));
        let radius = 0.6 * self.tunnel_width * swell / spacing;
        a * a + b * b < radius * radius
    }
}
