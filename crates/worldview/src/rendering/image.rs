//! A plain RGBA image and the PNG writer for it.

use std::fs::File;
use std::io::BufWriter;
use std::path::Path;

pub type Rgba = [u8; 4];

pub struct Image {
    pub width: usize,
    pub height: usize,
    pub pixels: Vec<Rgba>,
}

impl Image {
    pub fn from_pixels(width: usize, height: usize, pixels: Vec<Rgba>) -> Self {
        debug_assert_eq!(pixels.len(), width * height);
        Self { width, height, pixels }
    }

    pub fn write_png(&self, path: &Path) -> Result<(), String> {
        let error = |err: &dyn std::fmt::Display| format!("{}: {err}", path.display());
        let file = File::create(path).map_err(|err| error(&err))?;
        self.encode(BufWriter::new(file)).map_err(|err| error(&err))
    }

    /// The image as PNG file bytes.
    pub fn png_bytes(&self) -> Result<Vec<u8>, String> {
        let mut bytes = Vec::new();
        self.encode(&mut bytes).map_err(|err| err.to_string())?;
        Ok(bytes)
    }

    fn encode(&self, sink: impl std::io::Write) -> Result<(), png::EncodingError> {
        let mut encoder = png::Encoder::new(sink, self.width as u32, self.height as u32);
        encoder.set_color(png::ColorType::Rgba);
        encoder.set_depth(png::BitDepth::Eight);
        encoder.write_header()?.write_image_data(self.pixels.as_flattened())
    }
}

/// Mixes two colors, `t` = 0 gives `a`, 1 gives `b`.
pub fn mix(a: [u8; 3], b: [u8; 3], t: f64) -> [u8; 3] {
    let t = t.clamp(0.0, 1.0);
    [0, 1, 2].map(|channel| (f64::from(a[channel]) + (f64::from(b[channel]) - f64::from(a[channel])) * t).round() as u8)
}

/// Brightens or darkens a color by a factor.
pub fn shade(color: [u8; 3], factor: f64) -> [u8; 3] {
    color.map(|channel| (f64::from(channel) * factor).clamp(0.0, 255.0) as u8)
}

/// A color ramp through evenly spaced stops, `t` from 0 to 1.
pub fn ramp(stops: &[[u8; 3]], t: f64) -> [u8; 3] {
    let scaled = t.clamp(0.0, 1.0) * (stops.len() - 1) as f64;
    let index = (scaled.floor() as usize).min(stops.len() - 2);
    mix(stops[index], stops[index + 1], scaled - index as f64)
}

pub fn opaque([r, g, b]: [u8; 3]) -> Rgba {
    [r, g, b, 255]
}
