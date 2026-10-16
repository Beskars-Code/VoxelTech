//! The sun's daily circle across the sky.

use std::f64::consts::{FRAC_PI_2, PI};

/// Halvings when solving for the path: far below a thousandth of a degree.
const SOLVE_STEPS: u32 = 60;

/// The circle the sun follows each day: how far the sky's turning axis leans from straight up
/// (`tilt`, the latitude) and how far the sun sits from the sky's equator (`height`, the
/// declination). Moons follow circles about the same axis.
#[derive(Clone, Copy)]
pub(crate) struct SunPath {
    tilt: f64,
    height: f64,
}

impl SunPath {
    /// The path on which the sun is up for `daylight` of the day (0.5 to 0.9) and stands
    /// `noon_height` degrees above the horizon at noon.
    pub(crate) fn new(daylight: f64, noon_height: f64) -> Self {
        // At sunset the sun touches the horizon: tan(tilt) tan(height) = -cos(half the day's
        // turn). At noon it stands 90° - tilt + height high, so tilt = gap + height.
        let target = -(PI * daylight).cos();
        let gap = (90.0 - noon_height).to_radians();
        let error = |height: f64| (gap + height).tan() * height.tan() - target;
        // `error` rises from -target at height 0 to infinity as the tilt nears 90°.
        let (mut low, mut high) = (0.0, FRAC_PI_2 - gap - 1e-9);
        for _ in 0..SOLVE_STEPS {
            let middle = (low + high) / 2.0;
            if error(middle) < 0.0 { low = middle } else { high = middle }
        }
        let height = (low + high) / 2.0;
        Self { tilt: gap + height, height }
    }

    pub(crate) fn height(&self) -> f64 {
        self.height
    }

    /// The unit direction of the axis the sky turns about (the pole star), in world axes: x east, y up, z south.
    pub(crate) fn pole(&self) -> [f64; 3] {
        [0.0, self.tilt.sin(), -self.tilt.cos()]
    }

    /// The unit direction toward a body `hour` radians past its highest point (negative before)
    /// and `height` radians from the sky's equator, in world axes: x east, y up, z south.
    pub(crate) fn direction(&self, hour: f64, height: f64) -> [f64; 3] {
        let (tilt_sin, tilt_cos) = self.tilt.sin_cos();
        let (height_sin, height_cos) = height.sin_cos();
        let (hour_sin, hour_cos) = hour.sin_cos();
        // Axis = north·cos(tilt) + up·sin(tilt); at its highest a body is due south of the axis.
        let toward_noon = height_cos * hour_cos;
        [
            -height_cos * hour_sin,
            height_sin * tilt_sin + toward_noon * tilt_cos,
            -height_sin * tilt_cos + toward_noon * tilt_sin,
        ]
    }
}
