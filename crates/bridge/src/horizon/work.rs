//! Authoritative construction allowances and conservative Rust working-payload admission.

use super::source::Horizon;
use super::volume::{BlockState, EditedSection, Run};

pub(super) fn query_limits(max_runs: usize) -> Option<(usize, u64)> {
    let scaled = max_runs.checked_mul(512)?;
    Some((scaled.clamp(4 * 1024 * 1024, 64 * 1024 * 1024), u64::try_from(scaled).ok()?.clamp(1_048_576, 67_108_864)))
}

pub(super) fn bytes(horizon: &Horizon, runs: usize, faces: usize, sections: usize) -> Option<u64> {
    let source = source_bytes(horizon.height, runs, sections)?;
    let mesh = super::faces::work_bytes(faces)?;
    source.checked_add(mesh)
}

fn source_bytes(height: i32, runs: usize, sections: usize) -> Option<u64> {
    if runs == 0 { return (sections == 0).then_some(0); }
    if runs < 225 || sections > runs { return None; }
    if !(1..=i32::from(u16::MAX)).contains(&height) { return None; }
    let (query, _) = query_limits(runs)?;
    let count = u64::try_from(runs).ok()?;
    let sections = u64::try_from(sections).ok()?;
    // Capacity-11 B-trees have >=5 keys/non-root node. Outer/inner/weight node
    // ceilings 448/416/320B, <=2R endpoint-state entries and <=2R distinct Y values
    // give <=1152R+2KiB, including live weights during consumption.
    // Reduction node maps/live weights: 1152R+2KiB; retained/current columns: 80R+20KiB;
    // probe conversion: 48R+256B; wire-export overlap: 64R+24KiB. See the type bounds below.
    let phases = count.checked_mul(1152 + 80 + 48 + 64)?.checked_add(46 * 1024 + 256)?;
    // Section descriptors plus hash buckets/control bytes. Six buckets per live key
    // covers power-of-two growth and simultaneous old/new tables; extra bytes cover roots/padding.
    let descriptors = sections.checked_mul(size_of::<EditedSection<'_>>() as u64)?;
    let hash = sections.checked_mul(6)?.checked_add(16)?.checked_mul((size_of::<(i32, i32, i32)>() + 1) as u64)?.checked_add(4096)?;
    // Dense one-column arrays, whole-plant staging and generated BlockRun buffers are
    // already charged to query before allocation; H therefore needs no additional term.
    phases.checked_add(descriptors)?.checked_add(hash)?.checked_add(query as u64)
}

const _: () = {
    assert!(size_of::<Run>() <= 16);
    assert!(size_of::<BlockState>() <= 8);
    assert!(size_of::<EditedSection<'_>>() <= 64);
    assert!(size_of::<std::collections::BTreeMap<u8, u8>>() <= 24);
    assert!(size_of::<Vec<Run>>() <= 24);
    assert!(size_of::<worldgen::generate::BlockRun>() <= 12);
};
