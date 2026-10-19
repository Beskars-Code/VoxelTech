//! The round world far terrain draws: flat out to near terrain's edge, then curving down with
//! distance, so land sinks below the horizon as on a planet and the end of the view never shows.
//! The game's far terrain shader (`VoxelHorizonQuadVertexFactory.ush`) bends the same way.

/// Distances and heights in blocks.
#[derive(Clone, Copy, Debug)]
pub struct Planet {
    /// The curve's radius; 0 keeps the world flat.
    pub radius: f64,
    /// How far from the camera the world stays flat: near terrain's radius, so the seam does not move.
    pub flat: f64,
    /// The sea's height. Everything between the camera and a far tile is sea or land above it, so the sea's horizon
    /// hides what sinks below it.
    pub sea_level: f64,
}

impl Planet {
    pub const FLAT: Planet = Planet { radius: 0.0, flat: 0.0, sea_level: 0.0 };

    /// How far the sea's horizon lies from a camera at height `eye`; 0 on a flat world.
    pub fn horizon(&self, eye: f64) -> f64 {
        if self.radius <= 0.0 {
            return 0.0;
        }
        self.flat + (2.0 * self.radius * (eye - self.sea_level).max(0.0)).sqrt()
    }

    /// How far below where it stands a point `distance` blocks away (along the ground) is drawn.
    pub fn drop(&self, distance: f64) -> f64 {
        if self.radius <= 0.0 {
            return 0.0;
        }
        let beyond = (distance - self.flat).max(0.0);
        beyond * beyond / (2.0 * self.radius)
    }

    /// Whether a tile whose nearest point is `distance` away and whose top is at `top` sinks below the sea's
    /// horizon seen from height `eye`, by more than `margin` (radians). Its top is measured at its nearest point,
    /// where it stands highest, so the answer never hides a tile that shows.
    pub fn hides(&self, eye: f64, distance: f64, top: f64, margin: f64) -> bool {
        if self.radius <= 0.0 || distance <= self.flat {
            return false;
        }
        let rise = |at: f64, height: f64| (height - self.drop(at) - eye) / at;
        let tile = rise(distance, top);
        // The sea's highest point toward the tile, sampled from the flat edge out to the tile.
        let start = self.flat.max(1.0);
        let steps = 24;
        let sea = (0..=steps)
            .map(|step| start * (distance / start).powf(f64::from(step) / f64::from(steps)))
            .map(|at| rise(at, self.sea_level))
            .fold(f64::NEG_INFINITY, f64::max);
        tile < sea - margin
    }
}
