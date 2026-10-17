//! Writes PNG previews with several views side by side. A block shows three:
//! from above (top, east and south faces), from below (bottom, west and
//! north faces), and straight at the south face. A creature shows four:
//! front and back from above, then straight at its front and its right side.
//! An icon shows two, scaled up: on a dark background and on a light one. A
//! feature shows three samples of itself (see `feature_preview`).

use std::fs::File;
use std::io::BufWriter;
use std::path::Path;

use content::{Content, EntityType, Icon, Look, Rgb, VOXELS_PER_SIDE, VoxelModel};
use picture::{Figure, Voxels};

mod detailed;
pub(super) mod effect_preview;
pub(super) mod feature_preview;
pub(super) mod icon_sheet;
pub(super) mod animate;

pub(super) use detailed::DetailedBlock;

type Vec3 = [f32; 3];

const VIEW_PIXELS: usize = 320;
const GAP_PIXELS: usize = 16;
const BACKGROUND: Rgb = [40, 44, 52];
const LIGHT_BACKGROUND: Rgb = [196, 200, 208];
/// Preview pixels across one icon pixel.
const ICON_SCALE: usize = 24;
/// How many numbered creatures a varying look shows.
const NUMBERED_FIGURES: u32 = 8;
const BLOCK_VIEWS: [Vec3; 3] = [[-1.0, -1.0, -1.0], [1.0, 1.0, 1.0], [0.0, 0.0, -1.0]];
const BLOCK_HALF_EXTENT: f32 = 27.0;
/// A creature faces +x, with its right side toward +z.
const FIGURE_VIEWS: [Vec3; 4] = [[-1.0, -0.45, -0.7], [1.0, -0.45, 0.7], [-1.0, 0.0, 0.0], [0.0, 0.0, -1.0]];

pub fn write_block_png(model: &VoxelModel, path: &Path) -> Result<(), String> {
    write_png(model, &BLOCK_VIEWS, BLOCK_HALF_EXTENT, path)
}

/// A block with its raised details standing out of its faces.
pub fn write_detailed_block_png(block: &DetailedBlock, path: &Path) -> Result<(), String> {
    let room = block.size()[0] as f32 / VOXELS_PER_SIDE as f32;
    write_png(block, &BLOCK_VIEWS, BLOCK_HALF_EXTENT * room, path)
}

pub fn write_figure_png(figure: &Figure, path: &Path) -> Result<(), String> {
    let [x, y, z] = figure.size().map(|side| side as f32);
    let half_extent = 0.5 * (x * x + y * y + z * z).sqrt() + 2.0;
    write_png(figure, &FIGURE_VIEWS, half_extent, path)
}

pub fn write_icon_png(icon: &Icon, path: &Path) -> Result<(), String> {
    let (view_width, view_height) = (icon.width * ICON_SCALE, icon.height * ICON_SCALE);
    let width = 2 * view_width + 3 * GAP_PIXELS;
    let mut pixels = vec![BACKGROUND; width * (view_height + 2 * GAP_PIXELS)];
    for (index, backdrop) in [BACKGROUND, LIGHT_BACKGROUND].into_iter().enumerate() {
        let left = GAP_PIXELS + index * (view_width + GAP_PIXELS);
        for (y, x) in (0..view_height).flat_map(|y| (0..view_width).map(move |x| (y, x))) {
            let at = ((y / ICON_SCALE) * icon.width + x / ICON_SCALE) * 4;
            let [red, green, blue, alpha] = [0, 1, 2, 3].map(|channel| icon.rgba[at + channel]);
            pixels[(GAP_PIXELS + y) * width + left + x] = if alpha == 0 { backdrop } else { [red, green, blue] };
        }
    }
    write_rgb_png(&pixels, width, view_height + 2 * GAP_PIXELS, path)
}

/// Several creatures numbered 1, 2, ... in one look side by side, seen from the front right: how a wearable's varying colors spread.
pub fn write_numbered_figures_png(content: &Content, entity: &EntityType, look: &Look, path: &Path) -> Result<(), String> {
    let figures: Vec<Figure> = (1..=NUMBERED_FIGURES).map(|seed| Figure::numbered(content, entity, look, seed)).collect();
    write_voxel_views(&figures, FIGURE_VIEWS[0], path)
}

/// Several scenes side by side, each seen along `direction` and fitted to its own size.
pub fn write_voxel_views<V: Voxels>(scenes: &[V], direction: Vec3, path: &Path) -> Result<(), String> {
    let views: Vec<_> = scenes
        .iter()
        .map(|scene| {
            let [x, y, z] = scene.size().map(|side| side as f32);
            picture::render(scene, direction, 0.5 * (x * x + y * y + z * z).sqrt() + 1.0, VIEW_PIXELS)
        })
        .collect();
    write_views(views, path)
}

fn write_png(voxels: &impl Voxels, views: &[Vec3], half_extent: f32, path: &Path) -> Result<(), String> {
    write_views(views.iter().map(|direction| picture::render(voxels, *direction, half_extent, VIEW_PIXELS)).collect(), path)
}

/// Rendered views side by side on the background.
fn write_views(views: Vec<Vec<Option<Rgb>>>, path: &Path) -> Result<(), String> {
    let width = views.len() * VIEW_PIXELS + (views.len() + 1) * GAP_PIXELS;
    let height = VIEW_PIXELS + 2 * GAP_PIXELS;
    let mut pixels = vec![BACKGROUND; width * height];
    for (index, view) in views.into_iter().enumerate() {
        let left = GAP_PIXELS + index * (VIEW_PIXELS + GAP_PIXELS);
        for (at, color) in view.into_iter().enumerate() {
            if let Some(color) = color {
                pixels[(GAP_PIXELS + at / VIEW_PIXELS) * width + left + at % VIEW_PIXELS] = color;
            }
        }
    }
    write_rgb_png(&pixels, width, height, path)
}

/// Writes `width` by `height` pixels, row by row from the top.
pub fn write_rgb_png(pixels: &[Rgb], width: usize, height: usize, path: &Path) -> Result<(), String> {
    let error = |err: &dyn std::fmt::Display| format!("{}: {err}", path.display());
    let file = File::create(path).map_err(|err| error(&err))?;
    let mut encoder = png::Encoder::new(BufWriter::new(file), width as u32, height as u32);
    encoder.set_color(png::ColorType::Rgb);
    encoder.set_depth(png::BitDepth::Eight);
    let mut writer = encoder.write_header().map_err(|err| error(&err))?;
    writer.write_image_data(pixels.as_flattened()).map_err(|err| error(&err))
}
