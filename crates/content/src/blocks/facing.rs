//! Which way a placed block faces: up unless it hangs on a wall (a torch faces
//! away from its wall), later whichever way a player turns it (a bed). The
//! world stores it beside each block that does not face up.

/// The six ways a block can face, in the order the server and the game number them.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Facing {
    Up,
    Down,
    North,
    East,
    South,
    West,
}

/// One block along each facing, in `Facing::ALL` order: x east, y up, z south.
const STEPS: [[i64; 3]; 6] = [[0, 1, 0], [0, -1, 0], [0, 0, -1], [1, 0, 0], [0, 0, 1], [-1, 0, 0]];
/// Each facing's name in commands, in `Facing::ALL` order.
const NAMES: [&str; 6] = ["up", "down", "north", "east", "south", "west"];

impl Facing {
    pub const ALL: [Facing; 6] = [Facing::Up, Facing::Down, Facing::North, Facing::East, Facing::South, Facing::West];
    /// The four sides, where a block hangs on a wall.
    pub const SIDES: [Facing; 4] = [Facing::North, Facing::East, Facing::South, Facing::West];

    /// One block along it: x east, y up, z south.
    pub fn step(self) -> [i64; 3] {
        STEPS[self as usize]
    }

    /// Its number, its place in `ALL`: how the bridge and the server pass it.
    pub fn number(self) -> u8 {
        self as u8
    }

    pub fn from_number(number: u8) -> Option<Self> {
        Self::ALL.get(usize::from(number)).copied()
    }

    /// Its name in commands ("north").
    pub fn name(self) -> &'static str {
        NAMES[self as usize]
    }

    /// Whether it is one of the four sides.
    pub fn is_side(self) -> bool {
        Self::SIDES.contains(&self)
    }

    /// Turns a direction or an offset from a block's middle (x east, y up, z south) drawn facing north
    /// so it faces this way. Up and down leave it as it is.
    pub fn turn(self, [x, y, z]: [f32; 3]) -> [f32; 3] {
        match self {
            Facing::East => [-z, y, x],
            Facing::South => [-x, y, -z],
            Facing::West => [z, y, -x],
            Facing::North | Facing::Up | Facing::Down => [x, y, z],
        }
    }

    /// Undoes `turn`: what a direction or offset of a block facing this way was when drawn facing north.
    pub fn unturn(self, vector: [f32; 3]) -> [f32; 3] {
        match self {
            Facing::East => Facing::West.turn(vector),
            Facing::West => Facing::East.turn(vector),
            _ => self.turn(vector),
        }
    }

    /// Where a point of a block's model (blocks from its lowest corner) is once the block faces this way:
    /// moved by `shift` (blocks, as drawn), then turned about the block's middle.
    pub fn place(self, [x, y, z]: [f32; 3], [shift_x, shift_y, shift_z]: [f32; 3]) -> [f32; 3] {
        let [x, y, z] = self.turn([x - 0.5 + shift_x, y + shift_y, z - 0.5 + shift_z]);
        [x + 0.5, y, z + 0.5]
    }
}
