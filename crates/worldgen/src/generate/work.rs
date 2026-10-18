//! A query's monotonic allocation and visit allowance. Charges precede capacity growth;
//! dropped allocations are not refunded, so reallocation overlap is included automatically.

use std::cell::Cell;
use std::collections::{HashMap, HashSet};
use std::hash::Hash;

pub struct QueryWork<'a> {
    bytes: Cell<Option<usize>>,
    visits: Cell<Option<u64>>,
    cancelled: &'a dyn Fn() -> bool,
}

impl<'a> QueryWork<'a> {
    pub fn new(bytes: usize, visits: u64, cancelled: &'a dyn Fn() -> bool) -> Self {
        Self { bytes: Cell::new(Some(bytes)), visits: Cell::new(Some(visits)), cancelled }
    }

    pub fn unlimited() -> QueryWork<'static> {
        QueryWork { bytes: Cell::new(None), visits: Cell::new(None), cancelled: &never_cancelled }
    }

    pub fn check(&self) -> Option<()> { (!(self.cancelled)()).then_some(()) }

    pub fn step(&self) -> Option<()> {
        let Some(left) = self.visits.get() else { return Some(()); };
        self.check()?;
        self.visits.set(Some(left.checked_sub(1)?));
        Some(())
    }

    pub fn charge(&self, bytes: usize) -> Option<()> {
        let Some(left) = self.bytes.get() else { return Some(()); };
        self.check()?;
        self.bytes.set(Some(left.checked_sub(bytes)?));
        Some(())
    }

    pub(super) fn capacity<T>(&self, count: usize) -> Option<Vec<T>> {
        self.charge(count.checked_mul(size_of::<T>())?)?;
        let mut result = Vec::new();
        result.try_reserve_exact(count).ok()?;
        Some(result)
    }

    pub(super) fn filled<T: Clone>(&self, count: usize, value: T) -> Option<Vec<T>> {
        let mut result = self.capacity(count)?;
        result.resize(count, value);
        Some(result)
    }

    pub(super) fn copied<T: Copy>(&self, values: &[T]) -> Option<Vec<T>> {
        let mut result = self.capacity(values.len())?;
        result.extend_from_slice(values);
        Some(result)
    }

    pub(super) fn push<T>(&self, values: &mut Vec<T>, value: T) -> Option<()> {
        if values.len() == values.capacity() {
            let capacity = values.capacity().checked_mul(2)?.max(4);
            self.charge(capacity.checked_mul(size_of::<T>())?)?;
            values.try_reserve_exact(capacity - values.len()).ok()?;
        }
        values.push(value);
        Some(())
    }

    pub(super) fn boxed<T>(&self, value: T) -> Option<Box<T>> {
        self.charge(size_of::<T>())?;
        Some(Box::new(value))
    }

    // The current standard hash tables use power-of-two buckets and <=7/8 load.
    // Four times logical capacity, plus control padding, overcharges the next allocation.
    fn hash_growth<T>(&self, capacity: usize) -> Option<()> {
        let buckets = capacity.checked_add(1)?.checked_mul(4)?.checked_next_power_of_two()?;
        self.charge(buckets.checked_mul(size_of::<T>().checked_add(1)?)?.checked_add(64)?)
    }

    pub(super) fn insert<T: Eq + Hash>(&self, set: &mut HashSet<T>, value: T) -> Option<()> {
        self.step()?;
        if set.contains(&value) { return Some(()); }
        if set.len() == set.capacity() { self.hash_growth::<T>(set.capacity())?; set.try_reserve(1).ok()?; }
        set.insert(value);
        Some(())
    }

    pub(super) fn map_room<K: Eq + Hash, V>(&self, map: &mut HashMap<K, V>) -> Option<()> {
        if map.len() < map.capacity() { return Some(()); }
        self.hash_growth::<(K, V)>(map.capacity())?;
        map.try_reserve(1).ok()
    }
}

fn never_cancelled() -> bool { false }
