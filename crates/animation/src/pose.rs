//! Placing a creature's parts: each part turns on its joint by its
//! animation's motion, carried along by the part it rides on. A bend's joint
//! fillers turn part of the way its lower piece turns.

use content::{EntityType, FILL_SCALE, Inputs, PartMotion, VOXELS_PER_SIDE};

type Matrix = [[f32; 3]; 3];
type Vec3 = [f32; 3];

const IDENTITY: Matrix = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]];

/// Where one part's mesh goes, in blocks from the point between the feet
/// (`x` front, `y` up, `z` right). A part's mesh is built around its joint:
/// `axes` are where the mesh's own x, y and z point (a joint filler's a little
/// shorter than 1, drawing it smaller), and `at` is where its joint lands.
#[derive(Clone, Copy)]
pub struct Placement {
    pub axes: [Vec3; 3],
    pub at: Vec3,
}

/// A part's whole motion so far: `rotation` times a point at rest, plus `shift`.
#[derive(Clone, Copy)]
struct Transform {
    rotation: Matrix,
    shift: Vec3,
}

impl Transform {
    const REST: Self = Self { rotation: IDENTITY, shift: [0.0; 3] };

    fn apply(&self, point: Vec3) -> Vec3 {
        add(times(&self.rotation, point), self.shift)
    }
}

/// Every part posed for these inputs, in part order. A creature with no animation stands at rest.
pub fn pose(entity: &EntityType, inputs: &Inputs) -> Vec<Placement> {
    let count = entity.parts.len();
    let motions = entity.animation.as_ref().map_or_else(|| vec![PartMotion::default(); count], |animation| animation.evaluate(inputs, count));
    let side = VOXELS_PER_SIDE as f32;
    let mut moved: Vec<Transform> = Vec::with_capacity(count);
    let mut placements = Vec::with_capacity(count);
    for (part, own) in entity.parts.iter().zip(&motions) {
        let motion = &part.fill.map_or(*own, |fill| share(&motions[fill.piece], fill.share));
        let parent = part.parent.map_or(Transform::REST, |index| moved[index]);
        let pivot = part.pivot.map(|voxels| voxels / side);
        let joint = add(pivot, motion.offset.map(|voxels| voxels / side));
        // Moved to its joint, turned there, then carried by its parent.
        let rotation = multiply(&parent.rotation, &turn(motion));
        let at = parent.apply(joint);
        moved.push(Transform { rotation, shift: sub(at, times(&rotation, pivot)) });
        let size = if part.fill.is_some() { FILL_SCALE } else { 1.0 };
        placements.push(Placement { axes: [0, 1, 2].map(|axis| rotation.map(|row| row[axis] * size)), at });
    }
    placements
}

/// `share` of a motion: a joint filler's part of its lower piece's turn.
fn share(motion: &PartMotion, share: f32) -> PartMotion {
    PartMotion {
        pitch: motion.pitch * share,
        yaw: motion.yaw * share,
        roll: motion.roll * share,
        offset: motion.offset.map(|voxels| voxels * share),
    }
}

/// The placements turned `yaw` degrees around the up axis, toward the creature's right: its body turning.
pub fn turned(placements: &[Placement], yaw: f32) -> Vec<Placement> {
    let around = about_up(-yaw);
    placements
        .iter()
        .map(|placement| Placement { axes: placement.axes.map(|axis| times(&around, axis)), at: times(&around, placement.at) })
        .collect()
}

/// Roll first, then pitch, then yaw (see `PartMotion` for which way each turns).
fn turn(motion: &PartMotion) -> Matrix {
    let pitch = {
        let (sin, cos) = motion.pitch.to_radians().sin_cos();
        [[cos, -sin, 0.0], [sin, cos, 0.0], [0.0, 0.0, 1.0]]
    };
    let roll = {
        let (sin, cos) = motion.roll.to_radians().sin_cos();
        [[1.0, 0.0, 0.0], [0.0, cos, -sin], [0.0, sin, cos]]
    };
    multiply(&about_up(-motion.yaw), &multiply(&pitch, &roll))
}

/// Turning about the up axis from +x toward -z for positive degrees.
fn about_up(degrees: f32) -> Matrix {
    let (sin, cos) = degrees.to_radians().sin_cos();
    [[cos, 0.0, sin], [0.0, 1.0, 0.0], [-sin, 0.0, cos]]
}

fn multiply(a: &Matrix, b: &Matrix) -> Matrix {
    std::array::from_fn(|row| std::array::from_fn(|column| (0..3).map(|k| a[row][k] * b[k][column]).sum()))
}

fn times(matrix: &Matrix, point: Vec3) -> Vec3 {
    matrix.map(|row| row[0] * point[0] + row[1] * point[1] + row[2] * point[2])
}

fn add(a: Vec3, b: Vec3) -> Vec3 {
    [a[0] + b[0], a[1] + b[1], a[2] + b[2]]
}

fn sub(a: Vec3, b: Vec3) -> Vec3 {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}
