//! The details volume over each face is closed wherever a ray can come in: a shell `DETAIL_VOXELS` above the face,
//! and a skirt down to the face along every edge its block is open past. A ray coming in low over an open edge (a
//! block standing alone, a ledge seen from below its top) would otherwise never reach the details material, and the
//! flat face would show there instead.

use std::path::Path;

use content::{DETAIL_VOXELS, VOXELS_PER_SIDE};
use mesher::{MeshData, Mesher, PADDED_SIDE};

const SHELL: f32 = DETAIL_VOXELS as f32 / VOXELS_PER_SIDE as f32;

fn grass_mesher() -> (Mesher, u16) {
    let content = content::load_content(&Path::new(env!("CARGO_MANIFEST_DIR")).join("../../definitions")).expect("valid definitions");
    let palette: Vec<(u16, String)> = content.variants().enumerate().map(|(index, variant)| (index as u16 + 1, variant.id.to_string())).collect();
    let grass = palette.iter().find(|(_, id)| id == "voxeltech:grass_block").expect("grass block").0;
    (Mesher::new(&content, palette).expect("mesher"), grass)
}

/// A padded section holding `number` at each of `blocks` (padded coordinates) and air elsewhere.
fn section(number: u16, blocks: &[[usize; 3]]) -> Vec<u16> {
    let mut padded = vec![0; PADDED_SIDE.pow(3)];
    for &[x, y, z] in blocks {
        padded[x + PADDED_SIDE * (z + PADDED_SIDE * y)] = number;
    }
    padded
}

/// One quad of a mesh (two triangles, `a b c` and `a c d`): its corners' indices, the side its triangles face, and
/// the normal its vertices carry.
struct Quad {
    corners: [usize; 4],
    facing: [f32; 3],
    normal: [f32; 3],
}

fn quads(mesh: &MeshData) -> Vec<Quad> {
    mesh.indices
        .chunks(6)
        .map(|indices| {
            let corners = [indices[0], indices[1], indices[2], indices[5]].map(|index| index as usize);
            let [a, b, c] = [corners[0], corners[1], corners[2]].map(|index| mesh.positions[index]);
            let (ab, ac) = ([0, 1, 2].map(|axis| b[axis] - a[axis]), [0, 1, 2].map(|axis| c[axis] - a[axis]));
            let cross = [ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0]];
            let length = cross.iter().map(|value| value * value).sum::<f32>().sqrt();
            let second = [indices[3], indices[4]].map(|index| index as usize);
            assert_eq!(second, [corners[0], corners[2]], "each quad is two triangles sharing a diagonal");
            Quad { corners, facing: cross.map(|value| value / length), normal: mesh.normals[corners[0]] }
        })
        .collect()
}

fn axis_of(vector: [f32; 3]) -> (usize, bool) {
    let axis = (0..3).max_by(|&a, &b| vector[a].abs().total_cmp(&vector[b].abs())).expect("three axes");
    (axis, vector[axis] > 0.0)
}

fn same(a: f32, b: f32) -> bool {
    (a - b).abs() < 1e-4
}

/// Checks every quad of a details mesh whose blocks fill `[low, high]` (in blocks from the section's corner): caps lie
/// `SHELL` out from their face, cover it exactly and lie at depth 0; skirts face out past an edge of their face, stand
/// on it (texture coordinate 0 or 1 across it), carry their face's normal, and run from depth 255 on the face to 0 on
/// the shell. Returns how many caps and skirts there are.
fn check_volumes(mesh: &MeshData, low: [f32; 3], high: [f32; 3]) -> (usize, usize) {
    let (mut caps, mut skirts) = (0, 0);
    for quad in quads(mesh) {
        let (axis, positive) = axis_of(quad.normal);
        let plane = if positive { high[axis] } else { low[axis] };
        let shell = if positive { plane + SHELL } else { plane - SHELL };
        let (u_axis, v_axis) = ((axis + 1) % 3, (axis + 2) % 3);
        if axis_of(quad.facing) == (axis, positive) {
            caps += 1;
            for corner in quad.corners {
                assert!(same(mesh.positions[corner][axis], shell), "a cap lies one shell out from its face");
                assert_eq!(mesh.colors[corner][2], 0, "a cap lies at depth 0");
                assert!(mesh.uvs[corner].iter().all(|&uv| same(uv, 0.0) || same(uv, 1.0)), "a cap covers its face exactly");
            }
            continue;
        }
        skirts += 1;
        let (edge_axis, outward) = axis_of(quad.facing);
        assert_ne!(edge_axis, axis, "a skirt stands across its face");
        let across = usize::from(edge_axis == v_axis);
        assert!(edge_axis == u_axis || edge_axis == v_axis);
        for corner in quad.corners {
            let position = mesh.positions[corner];
            assert!(same(mesh.uvs[corner][across], if outward { 1.0 } else { 0.0 }), "a skirt stands on its face's edge");
            assert_eq!(mesh.tangents[corner][u_axis], 1.0, "a skirt keeps its face's texture axes");
            assert_eq!(mesh.bitangents[corner][v_axis], 1.0, "a skirt keeps its face's texture axes");
            let depth = mesh.colors[corner][2];
            if same(position[axis], plane) {
                assert_eq!(depth, 255, "a skirt's corner on the face lies at depth 255");
            } else {
                assert!(same(position[axis], shell), "a skirt reaches from the face to the shell");
                assert_eq!(depth, 0, "a skirt's corner on the shell lies at depth 0");
            }
        }
    }
    (caps, skirts)
}

#[test]
fn a_block_standing_alone_closes_every_face_volume() {
    let (mesher, grass) = grass_mesher();
    let meshes = mesher.mesh(&section(grass, &[[8, 8, 8]]));
    // Padded block 8 lies 7 to 8 blocks from the section's corner on each axis.
    let (caps, skirts) = check_volumes(&meshes.details, [7.0; 3], [8.0; 3]);
    assert_eq!((caps, skirts), (6, 24), "six faces, each open past all four edges");
    assert_eq!(meshes.details.positions.len(), 6 * 4 + 24 * 2, "a skirt shares its shell's two corners on its edge");
}

#[test]
fn flush_neighbors_need_no_skirt_between_them() {
    let (mesher, grass) = grass_mesher();
    let meshes = mesher.mesh(&section(grass, &[[8, 8, 8], [9, 8, 8]]));
    let mut skirts_between = 0;
    for quad in quads(&meshes.details) {
        let (axis, _) = axis_of(quad.facing);
        let on_shared_plane = quad.corners.iter().all(|&corner| same(meshes.details.positions[corner][0], 8.0));
        skirts_between += usize::from(axis == 0 && on_shared_plane && axis_of(quad.normal).0 != 0);
    }
    assert_eq!(skirts_between, 0, "the two blocks' tops, bottoms and sides go on into each other there");
    let caps = quads(&meshes.details).iter().filter(|quad| axis_of(quad.facing) == axis_of(quad.normal)).count();
    assert_eq!((caps, quads(&meshes.details).len() - caps), (10, 32), "ten faces; the shared edge has no skirts");
}

#[test]
fn ground_with_flush_neighbors_has_only_its_shell() {
    let (mesher, grass) = grass_mesher();
    let ground: Vec<[usize; 3]> = (1..=15).flat_map(|z| (1..=15).map(move |x| [x, 8, z])).collect();
    let meshes = mesher.mesh(&section(grass, &ground));
    let middle_top = quads(&meshes.details).into_iter().filter(|quad| {
        let corners = quad.corners.map(|corner| meshes.details.positions[corner]);
        axis_of(quad.normal) == (1, true) && corners.iter().all(|position| (6.0..=8.0).contains(&position[0]) && (6.0..=8.0).contains(&position[2]))
    });
    let shapes: Vec<bool> = middle_top.map(|quad| axis_of(quad.facing) == (1, true)).collect();
    assert_eq!(shapes, vec![true; 4], "the four tops in the middle of the ground have their shells and no skirts");
}
