//! Item icons: an item's voxels framed tight in a square, lit like
//! Minecraft's (the top brightest, the left side darker, the right side
//! darkest), glowing colors at full brightness, drawn supersampled with a thin
//! dark outline. A block with an `IconAnimation` loops through frames.

mod animation;
mod finish;
mod framing;

use content::{BlockType, Content, Look, ModelDefinition, Rgb, Variant, Wearable};

use self::animation::FrameLook;
use crate::view::{Hit, Vec3, View};
use crate::{Figure, Voxels};

/// A block's view: from above, showing its top, south and east faces, like Minecraft's blocks.
const BLOCK_VIEW: Vec3 = [-1.0, -0.8, -1.0];
/// A worn item's view: from the front (a creature faces +x), a little above and to its left, so its front is on the lit side.
const WORN_VIEW: Vec3 = [-1.0, -0.3, 0.35];
/// Rays per pixel along each side, averaged so edges stay smooth.
const SUPERSAMPLE: usize = 2;
/// The outline's width as a share of the icon's side: one screen pixel in a 48-pixel slot.
const OUTLINE_SHARE: f32 = 1.0 / 48.0;
/// Brightness of each face: Minecraft's item light.
const TOP: f32 = 1.0;
const LEFT: f32 = 0.8;
const RIGHT: f32 = 0.6;
const BOTTOM: f32 = 0.5;

/// What an item's icon shows: a worn item's wearable on its own, the block a block's item places, or an item's own model.
enum Subject<'a> {
    Worn(&'a Wearable),
    Block(&'a BlockType, &'a Variant),
    Model(&'a ModelDefinition),
}

/// How many frames item `item`'s icon loops through: 0 when it has nothing to
/// draw, 1 when it is still, `animated_frames` (the game's choice) when its block animates it.
pub fn item_icon_frames(content: &Content, item: &str, animated_frames: u32) -> u32 {
    match subject(content, item) {
        None => 0,
        Some(Subject::Block(block, _)) if block.icon_animation.is_some() => animated_frames.max(1),
        Some(_) => 1,
    }
}

/// Draws frame `frame` of `frames` of item `item`'s icon: `size` by `size`
/// RGBA8, rows top to bottom, transparent around it. `None` when the item has nothing to draw.
pub fn item_icon(content: &Content, item: &str, size: usize, frame: u32, frames: u32) -> Option<Vec<[u8; 4]>> {
    match subject(content, item)? {
        Subject::Worn(wearable) => {
            let entity = content.entity(wearable.entity.as_str()).expect("checked at load");
            let look: Look = [(wearable.slot.clone(), wearable.id.clone())].into();
            Some(draw(&Figure::new(content, entity, &look), WORN_VIEW, &[], &FrameLook::STILL, size))
        }
        Subject::Block(block, variant) => {
            let light_glow = block.light.iter().flat_map(|light| light.glow.iter().copied());
            let glowing: Vec<Rgb> = light_glow.chain(variant.glow.iter().map(|glow| glow.color)).collect();
            let look = animation::frame_look(block.icon_animation.as_ref(), frame as f32 / frames.max(1) as f32);
            Some(draw(&variant.model.bake(), BLOCK_VIEW, &glowing, &look, size))
        }
        Subject::Model(model) => Some(draw(&model.bake(), BLOCK_VIEW, &[], &FrameLook::STILL, size)),
    }
}

fn subject<'a>(content: &'a Content, item: &str) -> Option<Subject<'a>> {
    if let Some(wearable) = content.worn_wearable(item) {
        return Some(Subject::Worn(wearable));
    }
    let item = content.item(item)?;
    if let Some(model) = &item.model {
        return Some(Subject::Model(model));
    }
    let variant_id = item.places.as_ref()?;
    let block = content.block_of(variant_id.as_str())?;
    let variant = block.variants.iter().find(|variant| variant.id == *variant_id)?;
    Some(Subject::Block(block, variant))
}

/// The voxels seen along `direction`, framed, shaded, outlined and averaged down to `size` pixels.
fn draw(voxels: &impl Voxels, direction: Vec3, glowing: &[Rgb], look: &FrameLook, size: usize) -> Vec<[u8; 4]> {
    let outline = OUTLINE_SHARE * size as f32;
    let view = framing::frame(voxels, direction, (outline + 1.0) / size as f32);
    let samples: Vec<Option<Rgb>> =
        view.trace_all(voxels, size * SUPERSAMPLE).into_iter().map(|hit| hit.map(|hit| shade(hit, &view, glowing, look))).collect();
    finish::finish(&samples, size, SUPERSAMPLE, (outline * SUPERSAMPLE as f32).round() as usize)
}

/// A glowing color shines at its frame's brightness on every face; any other is lit by the face it shows.
fn shade(hit: Hit, view: &View, glowing: &[Rgb], look: &FrameLook) -> Rgb {
    let brightness = if glowing.contains(&hit.color) { look.glow(hit.color) } else { face_brightness(hit, view) };
    hit.color.map(|channel| (channel as f32 * brightness).round().clamp(0.0, 255.0) as u8)
}

/// The top brightest, the side on the view's left darker, the side on its right darker still, the bottom darkest.
fn face_brightness(hit: Hit, view: &View) -> f32 {
    match (hit.axis, hit.sign) {
        (1, 1) => TOP,
        (1, _) => BOTTOM,
        (axis, sign) if view.right[axis] * sign as f32 <= 0.0 => LEFT,
        _ => RIGHT,
    }
}
