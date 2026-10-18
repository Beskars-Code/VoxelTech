use std::path::Path;

use content::Content;
use rayon::prelude::*;
use worldgen::generate::{GeneratedSection, Palette, SectionPart, WorldPlan};

type Section = (i32, i32, u8, Vec<u16>, Vec<SectionPart>);

fn sections(generated: impl IntoIterator<Item = GeneratedSection>) -> Vec<Section> {
    let mut sections: Vec<_> = generated.into_iter().map(|section| {
        let mut parts = section.parts;
        parts.sort_unstable();
        (section.chunk_x, section.chunk_z, section.level, section.blocks, parts)
    }).collect();
    sections.sort_unstable_by_key(|section| (section.0, section.1, section.2));
    sections
}

fn plan(content: &Content, seed: u64) -> WorldPlan {
    let palette = Palette::new(content.variants().enumerate().map(|(index, variant)| (variant.id.to_string(), index as u16 + 1)));
    WorldPlan::new(content, content.home_world_type(), seed, &palette).expect("valid world")
}

#[test]
fn thread_counts_and_submission_order_preserve_generated_sections() {
    // Rule: seed and position determine every block and plant part, regardless of worker count or generation order.
    // Crossing zero and three-chunk vein-cell boundaries catches shared RNG/state and incorrectly scoped chunk caches.
    let content = content::load_content(&Path::new(env!("CARGO_MANIFEST_DIR")).join("../../definitions")).expect("valid definitions");
    let positions = [(-13, -13), (-4, -4), (-3, -3), (-1, 0), (0, -1), (0, 0), (2, 2), (3, 3)];
    for seed in [7392935333446433019, 11] {
        let plan = plan(&content, seed);
        let expected = sections(positions.iter().flat_map(|&(x, z)| plan.generate_chunk(x, z)));
        assert!(!expected.is_empty(), "fixture must exercise generated sections");
        for threads in [1, 4, 16] {
            let pool = rayon::ThreadPoolBuilder::new().num_threads(threads).build().expect("worker pool");
            let actual = pool.install(|| sections(positions.par_iter().rev().flat_map_iter(|&(x, z)| plan.generate_chunk(x, z)).collect::<Vec<_>>()));
            assert_eq!(actual, expected, "seed {seed}, {threads} workers");
        }
    }
}
