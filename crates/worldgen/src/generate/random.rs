//! Deterministic randomness for generation. The same seed and position always
//! give the same value, in any order and on any thread, so a section never
//! depends on which sections were generated before it (Rule 4).

/// Separate random streams, so features placed from the same position do not mirror each other.
pub const SOIL: u64 = 2;
pub const FLOOR: u64 = 3;
pub const VEIN: u64 = 4;
pub const VEIN_EDGE: u64 = 5;
pub const ORE: u64 = 6;
/// Block roughness inside a feature (ragged leaves, mixed rock).
pub const SHAPE: u64 = 7;
/// Where a tree's crown parts go.
pub const CROWN: u64 = 8;
/// Which ore a rock block shows.
pub const ACCENT: u64 = 9;
/// Vein outcrops: whether a vein shows rocks, and where.
pub const OUTCROP: u64 = 10;
/// Ground cover: which plant grows on a block, and (plus one per plant) its patches.
pub const COVER: u64 = 20;
/// Feature grids; each grid adds its spacing, so this stays far from the others.
pub const FEATURE: u64 = 1000;

/// A random value in `[0, 1)` for one position in one stream.
pub fn roll(seed: u64, stream: u64, a: i64, b: i64, c: i64) -> f64 {
    let mut h = seed ^ stream.wrapping_mul(0x9E37_79B9_7F4A_7C15);
    for value in [a, b, c] {
        h = mix(h ^ (value as u64).wrapping_mul(0xBF58_476D_1CE4_E5B9));
    }
    (h >> 11) as f64 / (1u64 << 53) as f64
}

/// A whole number in `[low, high]` from a roll.
pub fn between(roll: f64, [low, high]: [u32; 2]) -> u32 {
    (low + (roll * f64::from(high - low + 1)) as u32).min(high)
}

/// The index of the entry a roll lands on, each entry taking a share of `[0, 1)` by weight.
pub fn pick_weighted(weights: &[u32], roll: f64) -> usize {
    let total: u32 = weights.iter().sum();
    let mut target = roll * f64::from(total);
    for (index, &weight) in weights.iter().enumerate() {
        target -= f64::from(weight);
        if target < 0.0 {
            return index;
        }
    }
    weights.len() - 1
}

fn mix(mut z: u64) -> u64 {
    z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    z ^ (z >> 31)
}
