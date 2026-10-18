/// What a creature is doing, as its animation's formulas see it. The game and
/// blocktool's previews fill it every frame (`crates/animation`), easing each
/// value so motions blend instead of jumping.
#[derive(Clone, Copy, Default)]
pub struct Inputs {
    /// Seconds since the creature appeared.
    pub time: f64,
    /// Strides walked: whole strides, plus where in the current one. `wave(stride)` swings once per stride.
    /// It runs backward while the creature walks backward.
    pub stride: f64,
    /// How fast it walks, from 0 standing to 1 at its walk speed.
    pub walk: f64,
    /// How much of its walking goes across where its body faces: 1 straight to its right, -1 to its left,
    /// 0 straight ahead or back (or standing).
    pub side: f64,
    /// 1 while off the ground (jumping, falling), 0 on it or flying.
    pub air: f64,
    /// Up or down speed, in blocks per second: above 0 while rising, below 0 while falling.
    pub rise: f64,
    /// 1 while flying.
    pub fly: f64,
    /// 1 on landing from a jump or a fall, fading to 0 within half a second.
    pub land: f64,
    /// Degrees it looks up (below 0: down).
    pub look_pitch: f64,
    /// Degrees its head turns to its right of where its body faces (below 0: to its left).
    pub look_yaw: f64,
    /// How far through an arm swing it is (breaking, placing, attacking), from 0 to 1; 0 at rest.
    pub swing: f64,
    /// From 0 to 1, fixed for each creature, so a herd does not move in step.
    pub seed: f64,
    /// Each of `ACTIONS`, in order: 1 while the creature does it, 0 when it does not.
    pub actions: [f64; ACTIONS.len()],
}

/// Things a creature does that the game turns on and off (crouching, eating, placing a block, sitting), each an
/// input of this name. A new one is a name here; the game sets bit `n` of `Observed::actions` for `ACTIONS[n]`,
/// and the server's creature routes use the same bits.
pub const ACTIONS: [&str; 4] = ["crouch", "eat", "place", "sit"];

/// The inputs' names, in the order of `Inputs::values`: then the `ACTIONS`.
const INPUT_NAMES: [&str; 12] =
    ["time", "stride", "walk", "side", "air", "rise", "fly", "land", "look_pitch", "look_yaw", "swing", "seed"];

/// Every name an input goes by, in the order of `Inputs::values`.
pub(crate) fn input_names() -> Vec<&'static str> {
    INPUT_NAMES.iter().chain(&ACTIONS).copied().collect()
}

impl Inputs {
    /// The inputs in `input_names` order.
    pub(crate) fn values(&self) -> Vec<f64> {
        let mut values = vec![
            self.time,
            self.stride,
            self.walk,
            self.side,
            self.air,
            self.rise,
            self.fly,
            self.land,
            self.look_pitch,
            self.look_yaw,
            self.swing,
            self.seed,
        ];
        values.extend(self.actions);
        values
    }
}
