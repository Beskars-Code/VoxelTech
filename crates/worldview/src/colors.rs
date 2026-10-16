//! Each palette entry's map colors, from the same baked models the game draws.

use mesher::Mesher;

pub struct BlockColors {
    top: Vec<Option<[u8; 3]>>,
    side: Vec<Option<[u8; 3]>>,
}

impl BlockColors {
    /// Colors for palette numbers 0 (air) to `highest`.
    pub fn new(mesher: &Mesher, highest: u16) -> Self {
        let numbers = 0..=highest;
        Self {
            top: numbers.clone().map(|number| mesher.top_color(number)).collect(),
            side: numbers.map(|number| mesher.side_color(number)).collect(),
        }
    }

    /// Seen from above; `None` for air.
    pub fn top(&self, number: u16) -> Option<[u8; 3]> {
        self.top.get(usize::from(number)).copied().flatten()
    }

    /// Seen from the side; `None` for air.
    pub fn side(&self, number: u16) -> Option<[u8; 3]> {
        self.side.get(usize::from(number)).copied().flatten()
    }
}
