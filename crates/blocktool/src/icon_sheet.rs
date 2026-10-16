//! Item icons as a slot shows them at 1080p (48 screen pixels, filtered from
//! the game's 96-texel texture), enlarged so each screen pixel can be judged,
//! on a dark slot and on a light background: one row per item in
//! `item_icons.png`. An animated icon also writes the strip of its frames.
//! `--compare` puts an earlier sheet on the left, to judge a change to icons.

use std::fs::File;
use std::path::Path;

use content::{Content, Rgb};

use crate::preview::write_rgb_png;

/// The game's icon texture (two texels per screen pixel), what a 1080p slot shows of it, and its
/// animated icons' frames (FVoxelTheme::IconFrames).
const ICON_TEXELS: usize = 96;
const SHOWN_PIXELS: usize = 48;
const FRAMES: u32 = 12;
/// Sheet pixels per screen pixel.
const ENLARGE: usize = 3;
const GAP: usize = 12;
const SLOT: Rgb = [34, 38, 45];
const LIGHT: Rgb = [196, 200, 208];

/// Writes `item_icons.png` for the given items (every item with an icon when none), the
/// frames of the animated ones, and the sheet beside `compare` when given.
pub fn write_icon_sheet(content: &Content, ids: &[String], out_dir: &Path, compare: Option<&Path>) -> Result<(), String> {
    let ids: Vec<String> = if ids.is_empty() { content.items().map(|item| item.id.clone()).collect() } else { ids.to_vec() };
    std::fs::create_dir_all(out_dir).map_err(|err| format!("{}: {err}", out_dir.display()))?;
    let cell = SHOWN_PIXELS * ENLARGE;
    let mut sheet = Sheet::new(2 * cell + 3 * GAP, ids.len() * (cell + GAP) + GAP);
    for (row, id) in ids.iter().enumerate() {
        let shown = shown_frame(content, id, 0)?;
        for (column, backdrop) in [SLOT, LIGHT].into_iter().enumerate() {
            sheet.paint([GAP + column * (cell + GAP), GAP + row * (cell + GAP)], &shown, backdrop);
        }
        write_frames(content, id, out_dir)?;
    }
    sheet.write(&out_dir.join("item_icons.png"))?;
    match compare {
        Some(before) => Sheet::beside(&Sheet::read(before)?, &sheet).write(&out_dir.join("icons_before_after.png")),
        None => Ok(()),
    }
}

/// An animated icon's frames side by side on a slot: `item_icon_<id>_frames.png`.
fn write_frames(content: &Content, id: &str, out_dir: &Path) -> Result<(), String> {
    let frames = picture::item_icon_frames(content, id, FRAMES);
    if frames <= 1 {
        return Ok(());
    }
    let cell = SHOWN_PIXELS * ENLARGE;
    let mut strip = Sheet::new(frames as usize * (cell + GAP) + GAP, cell + 2 * GAP);
    for frame in 0..frames {
        strip.paint([GAP + frame as usize * (cell + GAP), GAP], &shown_frame(content, id, frame)?, SLOT);
    }
    strip.write(&out_dir.join(format!("item_icon_{}_frames.png", id.replace([':', '/'], "_"))))
}

/// The 48 screen pixels a slot shows of one frame: the texture filtered linearly at
/// half its size, which averages each two by two texels.
fn shown_frame(content: &Content, id: &str, frame: u32) -> Result<Vec<[u8; 4]>, String> {
    let icon = picture::item_icon(content, id, ICON_TEXELS, frame, FRAMES).ok_or_else(|| format!("'{id}' is not an item with an icon"))?;
    let texel = |x: usize, y: usize| icon[y * ICON_TEXELS + x];
    let pixel = |x: usize, y: usize| {
        let corners = [texel(2 * x, 2 * y), texel(2 * x + 1, 2 * y), texel(2 * x, 2 * y + 1), texel(2 * x + 1, 2 * y + 1)];
        [0, 1, 2, 3].map(|channel| (corners.iter().map(|corner| corner[channel] as u32).sum::<u32>() / 4) as u8)
    };
    Ok((0..SHOWN_PIXELS * SHOWN_PIXELS).map(|at| pixel(at % SHOWN_PIXELS, at / SHOWN_PIXELS)).collect())
}

struct Sheet {
    width: usize,
    height: usize,
    pixels: Vec<Rgb>,
}

impl Sheet {
    fn new(width: usize, height: usize) -> Self {
        Self { width, height, pixels: vec![SLOT; width * height] }
    }

    /// Two sheets side by side, `left` first.
    fn beside(left: &Sheet, right: &Sheet) -> Self {
        let mut both = Self::new(left.width + GAP + right.width, left.height.max(right.height));
        for (sheet, offset) in [(left, 0), (right, left.width + GAP)] {
            for (at, color) in sheet.pixels.iter().enumerate() {
                both.pixels[(at / sheet.width) * both.width + offset + at % sheet.width] = *color;
            }
        }
        both
    }

    /// Draws 48 shown pixels enlarged over `backdrop`, their top left at `corner`.
    fn paint(&mut self, corner: [usize; 2], shown: &[[u8; 4]], backdrop: Rgb) {
        for y in 0..SHOWN_PIXELS * ENLARGE {
            for x in 0..SHOWN_PIXELS * ENLARGE {
                let [red, green, blue, alpha] = shown[(y / ENLARGE) * SHOWN_PIXELS + x / ENLARGE];
                let blend = |over: u8, under: u8| ((over as u32 * alpha as u32 + under as u32 * (255 - alpha as u32)) / 255) as u8;
                self.pixels[(corner[1] + y) * self.width + corner[0] + x] = [blend(red, backdrop[0]), blend(green, backdrop[1]), blend(blue, backdrop[2])];
            }
        }
    }

    fn write(&self, path: &Path) -> Result<(), String> {
        write_rgb_png(&self.pixels, self.width, self.height, path)?;
        println!("{}", path.display());
        Ok(())
    }

    /// An RGB PNG such as an earlier `item_icons.png`.
    fn read(path: &Path) -> Result<Self, String> {
        let error = |err: &dyn std::fmt::Display| format!("{}: {err}", path.display());
        let file = File::open(path).map_err(|err| error(&err))?;
        let mut reader = png::Decoder::new(file).read_info().map_err(|err| error(&err))?;
        let mut bytes = vec![0; reader.output_buffer_size()];
        let info = reader.next_frame(&mut bytes).map_err(|err| error(&err))?;
        if info.color_type != png::ColorType::Rgb || info.bit_depth != png::BitDepth::Eight {
            return Err(error(&"not an 8-bit RGB PNG written by item-icons"));
        }
        let pixels = bytes[..info.buffer_size()].as_chunks::<3>().0.to_vec();
        Ok(Self { width: info.width as usize, height: info.height as usize, pixels })
    }
}
