//! What changes between an animated icon's frames: one look per frame, from
//! one function per kind of `IconAnimation`. A frame's phase runs from 0 to 1
//! over the loop, so any number of frames loops seamlessly.

use std::f32::consts::TAU;

use content::{IconAnimation, Rgb};

/// How much farther an icon's flame swings than the world's for the same `flicker`.
const FLICKER_GAIN: f32 = 2.0;

/// How one frame draws its glowing colors: `dimmed` at `brightness`, any other at full brightness.
pub(super) struct FrameLook<'a> {
    dimmed: &'a [Rgb],
    brightness: f32,
}

impl FrameLook<'_> {
    pub const STILL: FrameLook<'static> = FrameLook { dimmed: &[], brightness: 1.0 };

    /// How bright a glowing color draws in this frame, 1 for full brightness.
    pub fn glow(&self, color: Rgb) -> f32 {
        if self.dimmed.contains(&color) { self.brightness } else { 1.0 }
    }
}

/// The look of the frame at `phase` (0 to 1 over one loop); a still icon has one look.
pub(super) fn frame_look(animation: Option<&IconAnimation>, phase: f32) -> FrameLook<'_> {
    match animation {
        None => FrameLook::STILL,
        Some(IconAnimation::Flicker { colors, amount }) => FrameLook { dimmed: colors, brightness: flicker(*amount, phase) },
    }
}

/// The world's flame (FlameBrightness in UVoxelEffectsSubsystem) with its three waves turned into
/// whole turns per loop (2, 3 and 5, about as quick as the world's at the theme's pace). It swings
/// `FLICKER_GAIN` times as far, as an icon has no light around its flame to flicker with it, and
/// around full brightness, so the flame averages the block's glow.
fn flicker(amount: f32, phase: f32) -> f32 {
    let turn = TAU * phase;
    let wave = 0.25 * (2.0 * turn + 1.0).sin() + 0.15 * (3.0 * turn + 2.3).sin() + 0.1 * (5.0 * turn + 4.1).sin();
    (1.0 - FLICKER_GAIN * amount * wave).max(0.0)
}
