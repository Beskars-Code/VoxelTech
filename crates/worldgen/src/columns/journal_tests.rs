use std::{cell::RefCell, collections::BTreeMap, fs, path::PathBuf, sync::atomic::{AtomicU64, Ordering}};
use super::journal::{Identity, Journal, Transport};
use worldgen::generate::{GeneratedSection, SectionPart};

static NEXT: AtomicU64 = AtomicU64::new(0);
struct Fixture(PathBuf);
impl Fixture {
    fn new() -> Self {
        let path = std::env::temp_dir().join(format!("voxeltech-journal-{}-{}", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed)));
        fs::create_dir_all(&path).unwrap();
        Self(path)
    }
    fn journal(&self) -> Journal { Journal::new(&self.0) }
    fn pending(&self) -> bool { self.0.join("pending-columns.bin").exists() || self.0.join("pending-column.bin").exists() }
}
impl Drop for Fixture { fn drop(&mut self) { let _ = fs::remove_dir_all(&self.0); } }
fn identity() -> Identity { Identity { world_id: 7, seed: 42, palette: vec![(1, "voxeltech:stone".into())] } }
fn section(x: i32, level: u8) -> GeneratedSection {
    GeneratedSection { chunk_x: x, chunk_z: -3, level, blocks: vec![1; content::SECTION_BLOCKS.pow(3) as usize], parts: vec![SectionPart { cell: 2, part: 1 }], facings: Vec::new() }
}
fn copy(s: &GeneratedSection) -> GeneratedSection {
    GeneratedSection { chunk_x: s.chunk_x, chunk_z: s.chunk_z, level: s.level, blocks: s.blocks.clone(), parts: s.parts.clone(), facings: s.facings.clone() }
}
fn columns() -> Vec<((i32, i32), Vec<GeneratedSection>)> {
    vec![((2, -3), vec![section(2, 0), section(2, 1)]), ((3, -3), vec![section(3, 0)])]
}
#[derive(Default)]
struct Network {
    rows: RefCell<BTreeMap<(i32, i32, u8), GeneratedSection>>,
    calls: RefCell<Vec<usize>>,
    commit_limit: RefCell<Option<usize>>,
    reject_reads: RefCell<bool>,
}
impl Transport for Network {
    fn existing(&self, position: (i32, i32)) -> Result<Vec<GeneratedSection>, String> {
        if *self.reject_reads.borrow() { return Err("edited section".into()); }
        Ok(self.rows.borrow().values().filter(|s| (s.chunk_x, s.chunk_z) == position).map(copy).collect())
    }
    fn submit(&self, sections: Vec<GeneratedSection>) -> Result<(), String> {
        self.calls.borrow_mut().push(sections.len());
        let limit = self.commit_limit.borrow().unwrap_or(sections.len());
        for s in sections.into_iter().take(limit) { self.rows.borrow_mut().insert((s.chunk_x, s.chunk_z, s.level), s); }
        if self.commit_limit.borrow().is_some() { return Err("connection lost before confirmed acknowledgement".into()); }
        Ok(())
    }
}

// Why: Rule 2, a partial network commit must remain recoverable after process loss.
// What: The durable window survives failure; recovery submits only missing levels.
// How: Commit one real payload, lose the acknowledgement, reopen the file and resume.
#[test]
fn partial_commit_recovers_only_missing_sections() {
    let f = Fixture::new(); let n = Network::default();
    *n.commit_limit.borrow_mut() = Some(1);
    assert!(f.journal().submit(&identity(), columns(), &n).is_err());
    assert!(f.pending());
    *n.commit_limit.borrow_mut() = None;
    f.journal().resume(&identity(), false, &n).unwrap();
    assert_eq!(*n.calls.borrow(), vec![3, 2]);
    assert_eq!(n.rows.borrow().len(), 3);
    assert!(!f.pending());
}

// Why: Rule 2, losing a success acknowledgement must not duplicate committed work.
// What: A fully committed window is retired without another submit call.
// How: Lose the acknowledgement after every section commits, then reopen and resume.
#[test]
fn lost_acknowledgement_does_not_resubmit_committed_sections() {
    let f = Fixture::new(); let n = Network::default();
    *n.commit_limit.borrow_mut() = Some(3);
    assert!(f.journal().submit(&identity(), columns(), &n).is_err());
    *n.commit_limit.borrow_mut() = None;
    f.journal().resume(&identity(), false, &n).unwrap();
    assert_eq!(*n.calls.borrow(), vec![3]);
    assert!(!f.pending());
}

fn pending(f: &Fixture, n: &Network) {
    *n.commit_limit.borrow_mut() = Some(0);
    assert!(f.journal().submit(&identity(), columns(), n).is_err());
    *n.commit_limit.borrow_mut() = None;
    n.calls.borrow_mut().clear();
}

// Why: Rule 3, recovery must never replace edited or mismatched stored data.
// What: A mismatch in a later column prevents all recovery writes and keeps the journal.
// How: Persist a window, change a later stored payload or multipart cell, then resume.
#[test]
fn later_mismatch_prevents_every_recovery_write() {
    for change_parts in [false, true] {
        let f = Fixture::new(); let n = Network::default(); pending(&f, &n);
        let mut s = section(3, 0);
        if change_parts { s.parts[0].part = 9; } else { s.blocks[0] = 0; }
        n.rows.borrow_mut().insert((3, -3, 0), s);
        assert!(f.journal().resume(&identity(), false, &n).is_err());
        assert!(n.calls.borrow().is_empty()); assert!(f.pending());
    }
}

// Why: Rule 3, the real transport rejects columns containing player edits.
// What: An edited-column refusal leaves durable recovery data and sends nothing.
// How: Refuse the external read boundary during recovery.
#[test]
fn edited_column_is_preserved() {
    let f = Fixture::new(); let n = Network::default(); pending(&f, &n);
    *n.reject_reads.borrow_mut() = true;
    assert!(f.journal().resume(&identity(), false, &n).is_err());
    assert!(n.calls.borrow().is_empty()); assert!(f.pending());
}

// Why: Rule 3, old terrain must not enter a different world or palette.
// What: World/palette mismatch refuses recovery; dry-run never discards a stale seed.
// How: Reopen the same persisted window using each changed identity.
#[test]
fn identity_and_dry_run_guard_recovery() {
    let f = Fixture::new(); let n = Network::default(); pending(&f, &n);
    let mut other = identity(); other.world_id += 1;
    assert!(f.journal().resume(&other, false, &n).is_err());
    other = identity(); other.palette[0].1 = "voxeltech:sand".into();
    assert!(f.journal().resume(&other, false, &n).is_err());
    other = identity(); other.seed += 1;
    f.journal().resume(&other, true, &n).unwrap(); assert!(f.pending());
    f.journal().resume(&other, false, &n).unwrap(); assert!(!f.pending());
    assert!(n.calls.borrow().is_empty());
}

// Why: Rule 2, a truncated later record must not cause an earlier partial recovery write.
// What: Corrupt or unfinished files are retained and no submit occurs.
// How: Truncate the actual durable window, reopen and resume it.
#[test]
fn corruption_is_detected_before_any_recovery_write() {
    let f = Fixture::new(); let n = Network::default(); pending(&f, &n);
    let path = f.0.join("pending-columns.bin");
    let bytes = fs::read(&path).unwrap(); fs::write(&path, &bytes[..bytes.len() - 1]).unwrap();
    assert!(f.journal().resume(&identity(), false, &n).is_err());
    assert!(n.calls.borrow().is_empty()); assert!(f.pending());
}

// Why: Rule 4, upgrading must recover an already-written VTWGEXT2 journal.
// What: The legacy persisted-format contract still submits its original payload.
// How: Write an independent legacy byte fixture, then use the production recovery entry.
#[test]
fn legacy_single_column_journal_is_recovered() {
    let f = Fixture::new(); let n = Network::default();
    let mut b = b"VTWGEXT2".to_vec();
    b.extend(7u32.to_le_bytes()); b.extend(42u64.to_le_bytes());
    b.extend(2i32.to_le_bytes()); b.extend((-3i32).to_le_bytes()); b.extend(1u32.to_le_bytes());
    b.extend(1u16.to_le_bytes()); let name = b"voxeltech:stone";
    b.extend((name.len() as u32).to_le_bytes()); b.extend(name); b.extend(1u32.to_le_bytes()); b.push(0);
    for _ in 0..content::SECTION_BLOCKS.pow(3) { b.extend(1u16.to_le_bytes()); }
    b.extend(1u32.to_le_bytes()); b.extend(2u16.to_le_bytes()); b.extend(1u16.to_le_bytes());
    fs::write(f.0.join("pending-column.bin"), b).unwrap();
    f.journal().resume(&identity(), false, &n).unwrap();
    assert_eq!(*n.calls.borrow(), vec![1]); assert!(!f.pending());
    let rows = n.rows.borrow(); let s = rows.get(&(2, -3, 0)).unwrap();
    assert_eq!(s.blocks, section(2, 0).blocks); assert_eq!(s.parts, section(2, 0).parts);
}
