//! Coverage tiles and their mips. New cutout RGB filters by coverage; alpha is the covered share.

use std::collections::HashMap;

use content::stable_hash;

use crate::TILE_TEXELS;
use crate::atlases::face_texel;
use crate::block_shape::{BlockShape, pack};
use crate::direction::Direction;

pub(crate) struct CoverageTile {
    pub mips: Vec<Vec<u8>>,
}

pub(super) struct FaceImage {
    pub pixels: Vec<u8>,
    pub glow: u8,
}

impl CoverageTile {
    fn new(pixels: Vec<u8>) -> Self {
        let mut mips = vec![pixels];
        let mut side = TILE_TEXELS;
        while side > 1 {
            mips.push(half(mips.last().expect("mip zero"), side));
            side /= 2;
        }
        Self { mips }
    }
}

pub(super) struct TileStore {
    base: u32,
    tiles: Vec<CoverageTile>,
    hashes: HashMap<u64, Vec<usize>>,
}

impl TileStore {
    pub fn new(base: u32) -> Result<Self, String> {
        if base > u32::from(u16::MAX) + 1 { return Err("terrain atlas exceeds the coarse face's 16-bit tile limit".into()); }
        Ok(Self { base, tiles: Vec::new(), hashes: HashMap::new() })
    }

    pub fn insert(&mut self, pixels: Vec<u8>) -> Result<u16, String> {
        let hash = stable_hash(pixels.iter().copied());
        if let Some(index) = self.hashes.get(&hash).and_then(|indices| indices.iter().copied().find(|&index| self.tiles[index].mips[0] == pixels)) {
            return Ok(u16::try_from(self.base + index as u32).expect("stored tile passed the limit"));
        }
        let tile = u16::try_from(self.base + self.tiles.len() as u32)
            .map_err(|_| "coarse model profiles exceed the face's 16-bit atlas tile limit")?;
        let index = self.tiles.len();
        self.tiles.push(CoverageTile::new(pixels));
        self.hashes.entry(hash).or_default().push(index);
        Ok(tile)
    }

    pub fn finish(self) -> Vec<CoverageTile> {
        self.tiles
    }
}

pub(super) fn terrain_pixels(shape: &BlockShape, direction: Direction) -> FaceImage {
    image(shape, |u, v| {
        let [r, g, b, alpha] = face_texel(shape, direction, u, v);
        (alpha != 0).then_some([r, g, b])
    })
}

pub(super) fn image(shape: &BlockShape, mut hit: impl FnMut(usize, usize) -> Option<[u8; 3]>) -> FaceImage {
    let last = content::VOXELS_PER_SIDE - 1;
    let mut pixels = Vec::with_capacity(TILE_TEXELS * TILE_TEXELS * 4);
    let (mut glow, mut count) = (0u32, 0u32);
    for row in 0..TILE_TEXELS {
        for col in 0..TILE_TEXELS {
            let color = hit(col.min(last), row.min(last));
            if let Some(color) = color.filter(|_| row <= last && col <= last) {
                glow += u32::from(shape.glow(pack(color)));
                count += 1;
            }
            pixels.extend(color.map_or([0; 4], |[r, g, b]| [r, g, b, 255]));
        }
    }
    FaceImage { pixels, glow: (glow / count.max(1)) as u8 }
}

fn half(pixels: &[u8], side: usize) -> Vec<u8> {
    let mut result = Vec::with_capacity(side * side);
    for y in 0..side / 2 {
        for x in 0..side / 2 {
            let samples = [[0, 0], [1, 0], [0, 1], [1, 1]].map(|[dx, dy]| {
                let start = ((2 * y + dy) * side + 2 * x + dx) * 4;
                &pixels[start..start + 4]
            });
            let alpha: u32 = samples.iter().map(|sample| u32::from(sample[3])).sum();
            let rgb: [u8; 3] = std::array::from_fn(|channel| {
                if alpha == 0 { return 0; }
                (samples.iter().map(|sample| u32::from(sample[channel]) * u32::from(sample[3])).sum::<u32>() / alpha) as u8
            });
            result.extend([rgb[0], rgb[1], rgb[2], (alpha / 4) as u8]);
        }
    }
    result
}
