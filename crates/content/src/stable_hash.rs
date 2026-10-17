//! A hash that never changes between Rust versions, machines or servers, for numbers that must
//! stay the same over time: a world seed made from a word, a fingerprint to compare outputs.

/// FNV-1a over the bytes, 64 bits.
pub fn stable_hash(bytes: impl IntoIterator<Item = u8>) -> u64 {
    bytes.into_iter().fold(0xcbf2_9ce4_8422_2325, |hash, byte| (hash ^ u64::from(byte)).wrapping_mul(0x0100_0000_01b3))
}
