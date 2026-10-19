//! Each voxel takes light as its block's surface says (presets in `definitions/surfaces/`), and the game reads it from
//! the surface atlas: stone is rough rock that varies from voxel to voxel, while the gold in gold ore is metal that
//! glints in that rock.

use std::path::Path;

use content::{Content, Surface};
use mesher::{Mesher, PADDED_SIDE, TILE_TEXELS};

fn content() -> Content {
    content::load_content(&Path::new(env!("CARGO_MANIFEST_DIR")).join("../../definitions")).expect("valid definitions")
}

/// A mesher for every variant, and the palette number of each of `ids`.
fn mesher<const N: usize>(content: &Content, ids: [&str; N]) -> (Mesher, [u16; N]) {
    let palette: Vec<(u16, String)> = content.variants().enumerate().map(|(index, variant)| (index as u16 + 1, variant.id.to_string())).collect();
    let numbers = ids.map(|id| palette.iter().find(|(_, variant)| variant == id).unwrap_or_else(|| panic!("no variant {id}")).0);
    (Mesher::new(content, palette).expect("mesher"), numbers)
}

fn preset(content: &Content, id: &str) -> Surface {
    content.surface_presets().find(|preset| preset.id.as_str() == id).unwrap_or_else(|| panic!("no surface preset {id}")).surface
}

/// The surface atlas texels (roughness, specular, metallic, facets) of the top face of a lone block of `number`.
fn top_surface(mesher: &Mesher, number: u16) -> Vec<[u8; 4]> {
    let mut padded = vec![0; PADDED_SIDE.pow(3)];
    padded[8 + PADDED_SIDE * (8 + PADDED_SIDE * 8)] = number;
    let mesh = mesher.mesh(&padded).solid;
    let tile = mesh.normals.iter().position(|normal| normal[1] > 0.5).map(|top| mesh.tiles[top] as usize).expect("a top face");
    let atlas = mesher.atlas();
    let per_row = atlas.tiles_per_row as usize;
    let (width, origin) = (per_row * TILE_TEXELS, [(tile % per_row) * TILE_TEXELS, (tile / per_row) * TILE_TEXELS]);
    let voxels = TILE_TEXELS - 1;
    (0..voxels * voxels)
        .map(|index| {
            let at = ((origin[1] + index / voxels) * width + origin[0] + index % voxels) * 4;
            atlas.surfaces[0][at..at + 4].try_into().expect("four bytes")
        })
        .collect()
}

fn byte(value: f32) -> u8 {
    (value * 255.0).round() as u8
}

/// Whether a texel is `surface`, its roughness anywhere `variation` lets it stray.
fn is(texel: [u8; 4], surface: Surface) -> bool {
    let low = byte((surface.roughness - surface.variation / 2.0).max(0.0)).saturating_sub(1);
    let high = byte((surface.roughness + surface.variation / 2.0).min(1.0)).saturating_add(1);
    (low..=high).contains(&texel[0]) && texel[1] == byte(surface.specular) && texel[2] == byte(surface.metallic) && texel[3] == byte(surface.facets)
}

#[test]
fn stone_is_rough_rock_that_varies_voxel_by_voxel() {
    let content = content();
    let rock = preset(&content, "voxeltech:rock");
    let (mesher, [stone]) = mesher(&content, ["voxeltech:stone"]);
    let texels = top_surface(&mesher, stone);
    assert!(texels.iter().all(|&texel| is(texel, rock)), "every stone voxel is rock");
    let mut roughness: Vec<u8> = texels.iter().map(|texel| texel[0]).collect();
    roughness.sort_unstable();
    roughness.dedup();
    assert!(roughness.len() > 8, "rock's roughness varies from voxel to voxel, found {} values", roughness.len());
    assert!(rock.facets > 0.0 && rock.metallic == 0.0, "rock tilts its voxels and is no metal");
}

#[test]
fn the_gold_in_gold_ore_glints_as_metal_in_its_rock() {
    let content = content();
    let (rock, metal) = (preset(&content, "voxeltech:rock"), preset(&content, "voxeltech:metal_ore"));
    let (mesher, [gold]) = mesher(&content, ["voxeltech:ore/gold"]);
    let texels = top_surface(&mesher, gold);
    let flecks = texels.iter().filter(|&&texel| is(texel, metal)).count();
    let stone = texels.iter().filter(|&&texel| is(texel, rock)).count();
    assert_eq!(flecks + stone, texels.len(), "every voxel of gold ore is its gold's metal or the stone's rock");
    assert!(flecks > 20 && stone > flecks, "some voxels are gold, most stay rock: {flecks} gold, {stone} rock");
    assert!(metal.metallic == 1.0 && metal.facets > rock.facets && metal.roughness < rock.roughness, "gold shines and glints more than rock");
}
