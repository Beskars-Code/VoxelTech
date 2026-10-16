//! Smooth noise for terrain, climate and caves. Every function is a pure
//! function of seed and position (Rule 4). Values run roughly from -1 to 1.

use super::random::roll;

/// How round ridge crests are; 0 would leave a sharp crease wherever the noise crosses zero.
const CREST_SOFTNESS: f64 = 0.004;

/// 2D value noise with its slope: `(value, d/dx, d/dz)`. The slope lets
/// erosion flatten detail on steep ground.
pub fn noise_2d(seed: u64, stream: u64, x: f64, z: f64) -> (f64, f64, f64) {
    let (x0, z0) = (x.floor(), z.floor());
    let (fx, fz) = (x - x0, z - z0);
    let (ux, uz) = (quintic(fx), quintic(fz));
    let (dux, duz) = (quintic_slope(fx), quintic_slope(fz));
    let corner = |dx: i64, dz: i64| 2.0 * roll(seed, stream, x0 as i64 + dx, z0 as i64 + dz, 0) - 1.0;
    let (a, b, c, d) = (corner(0, 0), corner(1, 0), corner(0, 1), corner(1, 1));
    let (k1, k2, k3) = (b - a, c - a, a - b - c + d);
    let value = a + k1 * ux + k2 * uz + k3 * ux * uz;
    (value, dux * (k1 + k3 * uz), duz * (k2 + k3 * ux))
}

/// 3D value noise.
pub fn noise_3d(seed: u64, stream: u64, x: f64, y: f64, z: f64) -> f64 {
    let (x0, y0, z0) = (x.floor(), y.floor(), z.floor());
    let (ux, uy, uz) = (quintic(x - x0), quintic(y - y0), quintic(z - z0));
    let (ix, iy, iz) = (x0 as i64, y0 as i64, z0 as i64);
    let corner = |dx: i64, dy: i64, dz: i64| 2.0 * roll(seed, stream ^ ((iy + dy) as u64).wrapping_mul(0x2545_F491_4F6C_DD1D), ix + dx, iz + dz, iy + dy) - 1.0;
    let lerp = |a: f64, b: f64, t: f64| a + (b - a) * t;
    let near = lerp(lerp(corner(0, 0, 0), corner(1, 0, 0), ux), lerp(corner(0, 0, 1), corner(1, 0, 1), ux), uz);
    let far = lerp(lerp(corner(0, 1, 0), corner(1, 1, 0), ux), lerp(corner(0, 1, 1), corner(1, 1, 1), ux), uz);
    lerp(near, far, uy)
}

/// Layered 2D noise: `octaves` layers, each half as strong and twice as fine,
/// turned a little each time so no grid shows.
pub fn fractal_2d(seed: u64, stream: u64, x: f64, z: f64, octaves: u32) -> f64 {
    let (mut sum, mut amplitude, mut total) = (0.0, 1.0, 0.0);
    let (mut px, mut pz) = (x, z);
    for octave in 0..octaves {
        sum += amplitude * noise_2d(seed, stream + u64::from(octave), px, pz).0;
        total += amplitude;
        amplitude *= 0.5;
        (px, pz) = turn(px, pz);
    }
    sum / total
}

/// Layered 3D noise, `octaves` layers.
pub fn fractal_3d(seed: u64, stream: u64, x: f64, y: f64, z: f64, octaves: u32) -> f64 {
    let (mut sum, mut amplitude, mut total, mut frequency) = (0.0, 1.0, 0.0, 1.0);
    for octave in 0..octaves {
        sum += amplitude * noise_3d(seed, stream + u64::from(octave), x * frequency, y * frequency, z * frequency);
        total += amplitude;
        amplitude *= 0.5;
        frequency *= 2.0;
    }
    sum / total
}

/// Eroded ridged noise from 0 to 1: sharp ridgelines, with each finer layer
/// weakened where the layers before it are steep, so slopes stay smooth and
/// detail gathers in valleys and on crests, like water-carved mountains.
pub fn eroded_ridges(seed: u64, stream: u64, x: f64, z: f64, octaves: u32) -> f64 {
    let (mut sum, mut amplitude, mut total, mut frequency) = (0.0, 1.0, 0.0, 1.0);
    let (mut slope_x, mut slope_z) = (0.0, 0.0);
    let (mut px, mut pz) = (x, z);
    for octave in 0..octaves {
        let (value, dx, dz) = noise_2d(seed, stream + u64::from(octave), px, pz);
        // A softened absolute value keeps crests sharp without leaving hairline creases.
        let ridge = 1.0 - (value * value + CREST_SOFTNESS).sqrt();
        // The noise's own slope (smooth everywhere, unlike the ridge's, which flips at each crest).
        slope_x += amplitude * dx * frequency;
        slope_z += amplitude * dz * frequency;
        sum += amplitude * ridge * ridge / (1.0 + 0.75 * (slope_x * slope_x + slope_z * slope_z));
        total += amplitude;
        amplitude *= 0.5;
        frequency *= 2.0;
        (px, pz) = turn(px, pz);
    }
    sum / total
}

/// Gullies: stripes that run along `(along_x, along_z)` (downhill), placed
/// around random points in a grid and blended, so they wander and branch like
/// water-cut channels. From -1 (channel floor) to 1 (between channels). Based
/// on Clay John's eroded-terrain technique, which runevision's erosion filter builds on.
pub fn gullies(seed: u64, stream: u64, x: f64, z: f64, along_x: f64, along_z: f64) -> f64 {
    let (cell_x, cell_z) = (x.floor(), z.floor());
    let (mut sum, mut weights) = (0.0, 0.0);
    for i in -1..=1 {
        for j in -1..=1 {
            let (cx, cz) = (cell_x as i64 + i, cell_z as i64 + j);
            let point_x = cx as f64 + roll(seed, stream, cx, cz, 0);
            let point_z = cz as f64 + roll(seed, stream, cx, cz, 1);
            let (px, pz) = (x - point_x, z - point_z);
            let weight = (-2.0 * (px * px + pz * pz)).exp();
            let across = px * along_z - pz * along_x;
            sum += weight * (across * std::f64::consts::TAU).cos();
            weights += weight;
        }
    }
    sum / weights
}

/// The noise level an `amount` from 0 (nothing) to 1 (nearly everything) starts
/// at: layered noise rarely leaves -0.5 to 0.5, so the amount spans that range.
pub fn noise_level(amount: f64) -> f64 {
    0.5 - amount
}

/// 0 at `edge0`, 1 at `edge1`, smooth in between (either way round).
pub fn smoothstep(edge0: f64, edge1: f64, x: f64) -> f64 {
    let t = ((x - edge0) / (edge1 - edge0)).clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}

/// Doubles the scale and rotates by about 37 degrees, so layers do not line up.
fn turn(x: f64, z: f64) -> (f64, f64) {
    (1.6 * x - 1.2 * z + 17.3, 1.2 * x + 1.6 * z - 9.1)
}

fn quintic(t: f64) -> f64 {
    t * t * t * (t * (t * 6.0 - 15.0) + 10.0)
}

fn quintic_slope(t: f64) -> f64 {
    30.0 * t * t * (t * (t - 2.0) + 1.0)
}
