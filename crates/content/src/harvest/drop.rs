//! What breaking a block or killing a creature gives: entries of items, each with its own count and chance.

use serde::Deserialize;

use crate::Content;
use crate::items::LARGEST_STACK;

/// One entry of what something drops. Entries are independent: each rolls its own chance and count.
#[derive(Clone, Debug, PartialEq)]
pub struct ItemDrop {
    /// An item's ID.
    pub item: String,
    /// The fewest and most it gives, both included (`[1, 1]` for exactly one).
    pub count: [u32; 2],
    /// How likely it drops at all, above 0, at most 1.
    pub chance: f32,
}

impl ItemDrop {
    /// How many this entry gives for two random numbers from 0 up to (not including) 1: `chance_roll` decides
    /// whether it drops at all, `count_roll` how many from its range.
    pub fn roll(&self, chance_roll: f32, count_roll: f32) -> u32 {
        if chance_roll >= self.chance {
            return 0;
        }
        let [least, most] = self.count;
        let span = most - least + 1;
        least + ((count_roll * span as f32) as u32).min(span - 1)
    }
}

/// An entry as files write it: `{ "item": "voxeltech:flint", "count": [1, 2], "chance": 0.2 }`.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct DropFile {
    item: String,
    #[serde(default)]
    count: Option<DropCount>,
    #[serde(default = "always")]
    chance: f32,
}

/// `count`: a number, or `[min, max]`.
#[derive(Clone, Copy, Deserialize)]
#[serde(untagged)]
enum DropCount {
    Exactly(u32),
    Between([u32; 2]),
}

fn always() -> f32 {
    1.0
}

/// Checks the entries' counts and chances; their items are checked once items load (`check_drop_items`).
pub(crate) fn check_drops(files: &[DropFile]) -> Result<Vec<ItemDrop>, String> {
    files.iter().enumerate().map(|(index, file)| check_drop(file).map_err(|message| format!("entry {}: {message}", index + 1))).collect()
}

fn check_drop(file: &DropFile) -> Result<ItemDrop, String> {
    let count = match file.count.unwrap_or(DropCount::Exactly(1)) {
        DropCount::Exactly(count) => [count, count],
        DropCount::Between(range) => range,
    };
    let [least, most] = count;
    if least > most || !(1..=LARGEST_STACK).contains(&most) {
        return Err(format!("'count' must be a number or [min, max] with min at most max and max from 1 to {LARGEST_STACK}"));
    }
    if !(file.chance > 0.0 && file.chance <= 1.0) {
        return Err(format!("'chance' must be above 0 and at most 1, found {}", file.chance));
    }
    Ok(ItemDrop { item: file.item.clone(), count, chance: file.chance })
}

/// Every entry names an item, checked once every item is loaded.
pub(crate) fn check_drop_items(drops: &[ItemDrop], content: &Content) -> Result<(), String> {
    match drops.iter().find(|entry| content.item(&entry.item).is_none()) {
        Some(entry) => Err(format!("there is no item '{}'", entry.item)),
        None => Ok(()),
    }
}
