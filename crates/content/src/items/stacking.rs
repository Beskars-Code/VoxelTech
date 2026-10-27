//! How many of one item share a slot: one (a tool), a set number (a bucket's 16), or a full stack of whatever
//! size the container's slots hold (blocks, ingots, food).

use serde::Deserialize;

/// The most items one slot can hold, in any container.
pub const LARGEST_STACK: u32 = 999;

/// How many items a full stack holds in a player's containers (backpack, hotbar, crafting grid). Another
/// container may hold another size (the server's `container.stack_limit`).
pub const FULL_STACK: u32 = 64;

/// How an item stacks in a slot.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Stacking {
    /// One per slot: tools, worn items, spawn eggs, full buckets.
    Single,
    /// Up to this many (2 to `LARGEST_STACK`), or the container's full stack when that is smaller: the bucket's 16.
    Limited(u32),
    /// Up to the container's full stack: block items, ingots, gems, food.
    Full,
}

/// How many of an item stacking `stacking` one slot holds, in a container whose full stack is `full`.
pub fn slot_limit(stacking: Stacking, full: u32) -> u32 {
    match stacking {
        Stacking::Single => 1,
        Stacking::Limited(most) => most.min(full),
        Stacking::Full => full,
    }
}

/// `stack` as files write it: a number from 1 to `LARGEST_STACK` (1 for one per slot), or `"full"`.
#[derive(Clone, Copy, Deserialize)]
#[serde(untagged)]
pub(crate) enum StackFile {
    Count(u32),
    Full(FullWord),
}

#[derive(Clone, Copy, Deserialize)]
#[serde(rename_all = "lowercase")]
pub(crate) enum FullWord {
    Full,
}

impl Default for StackFile {
    fn default() -> Self {
        StackFile::Count(1)
    }
}

impl StackFile {
    pub(crate) fn check(self) -> Result<Stacking, String> {
        match self {
            StackFile::Full(_) => Ok(Stacking::Full),
            StackFile::Count(1) => Ok(Stacking::Single),
            StackFile::Count(count) if (2..=LARGEST_STACK).contains(&count) => Ok(Stacking::Limited(count)),
            StackFile::Count(count) => Err(format!("'stack' must be from 1 to {LARGEST_STACK} or \"full\", found {count}")),
        }
    }
}
