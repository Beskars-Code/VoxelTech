//! The six directions a face can point. Axis 0 is x (east), 1 is y (up), 2 is z (south).

#[derive(Clone, Copy)]
pub struct Direction {
    pub axis: usize,
    pub positive: bool,
}

pub const DIRECTIONS: [Direction; 6] = [
    Direction { axis: 0, positive: true },
    Direction { axis: 0, positive: false },
    Direction { axis: 1, positive: true },
    Direction { axis: 1, positive: false },
    Direction { axis: 2, positive: true },
    Direction { axis: 2, positive: false },
];

impl Direction {
    pub fn index(self) -> usize {
        self.axis * 2 + usize::from(!self.positive)
    }

    /// One step along this direction.
    pub fn step(self) -> [i32; 3] {
        let mut step = [0; 3];
        step[self.axis] = if self.positive { 1 } else { -1 };
        step
    }

    /// The two axes across a face: `u` then `v`, ordered so `u x v` points along `+axis`.
    pub fn across(self) -> (usize, usize) {
        ((self.axis + 1) % 3, (self.axis + 2) % 3)
    }

    /// The cell at `layer` along this direction (counting from the far side, so
    /// `layer` = last is the outermost layer facing this way) and `(u, v)` across it.
    pub fn cell(self, layer: usize, u: usize, v: usize) -> [usize; 3] {
        let last = content::VOXELS_PER_SIDE - 1;
        let (u_axis, v_axis) = self.across();
        let mut position = [0; 3];
        position[self.axis] = if self.positive { layer } else { last - layer };
        position[u_axis] = u;
        position[v_axis] = v;
        position
    }

    pub fn normal(self) -> [f32; 3] {
        self.step().map(|step| step as f32)
    }
}
