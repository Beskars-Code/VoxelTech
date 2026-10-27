//! What a block does beyond how it looks: the tool it wants (`harvest`), what breaking it gives (`drops`), how long
//! its item burns (`fuel`) and what right click on it opens (`opens`). A variant's own value replaces its block's.

use serde::Deserialize;

use super::block_type::Variant;
use crate::Content;
use crate::content_error::ContentError;
use crate::content_id::ContentId;
use crate::harvest::{DropFile, Harvest, ItemDrop, check_drop_items, check_drops};

/// The most slots a block's storage holds.
const LARGEST_STORAGE: u32 = 81;

/// What right click on a placed block opens.
#[derive(Clone, Debug, PartialEq, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Opens {
    /// A 3x3 crafting grid that makes workbench recipes as well as hand ones: `"workbench"`.
    Workbench,
    /// Storage of this many slots, such as a chest's 27: `{ "storage": 27 }`.
    Storage(u32),
    /// A machine's slots and work, such as a furnace's: `{ "machine": "voxeltech:furnace" }`.
    Machine(ContentId),
}

/// A block's or a variant's own values, checked; `None` where it says nothing.
#[derive(Clone, Default)]
pub(crate) struct Uses {
    pub harvest: Option<Harvest>,
    pub drops: Option<Vec<ItemDrop>>,
    pub fuel: Option<f32>,
    pub opens: Option<Opens>,
}

impl Uses {
    /// Checks the values a block or variant file gives. Tool kinds, machines and drop items are checked once
    /// they all load (`check_uses`).
    pub fn read(harvest: &Option<Harvest>, drops: &Option<Vec<DropFile>>, fuel: Option<f32>, opens: &Option<Opens>) -> Result<Self, String> {
        let drops = drops.as_deref().map(check_drops).transpose().map_err(|message| format!("'drops' {message}"))?;
        if let Some(seconds) = fuel {
            check_fuel(seconds)?;
        }
        if let Some(Opens::Storage(slots)) = opens
            && !(1..=LARGEST_STORAGE).contains(slots)
        {
            return Err(format!("'opens.storage' must be from 1 to {LARGEST_STORAGE} slots, found {slots}"));
        }
        Ok(Self { harvest: harvest.clone(), drops, fuel, opens: opens.clone() })
    }

    /// These values over `base`'s: each one given replaces the base's.
    pub fn over(self, base: &Uses) -> Uses {
        Uses {
            harvest: self.harvest.or_else(|| base.harvest.clone()),
            drops: self.drops.or_else(|| base.drops.clone()),
            fuel: self.fuel.or(base.fuel),
            opens: self.opens.or_else(|| base.opens.clone()),
        }
    }
}

/// Every variant's harvest names a tool kind some form defines, its machine exists and its drops are items: checked
/// once forms, machines and items are loaded.
pub(crate) fn check_uses(content: &Content) -> Result<(), ContentError> {
    for variant in content.variants() {
        check_variant_uses(variant, content).map_err(|message| ContentError::new(format!("blocks ({})", variant.id), message))?;
    }
    Ok(())
}

fn check_variant_uses(variant: &Variant, content: &Content) -> Result<(), String> {
    if let Some(harvest) = &variant.harvest
        && !content.tool_kinds().any(|kind| kind == harvest.tool)
    {
        let kinds: Vec<&str> = content.tool_kinds().collect();
        return Err(format!("'harvest.tool': no tool form makes a '{}'; the tool kinds are: {}", harvest.tool, kinds.join(", ")));
    }
    if let Some(Opens::Machine(machine)) = &variant.opens
        && content.machine(machine.as_str()).is_none()
    {
        return Err(format!("'opens.machine': there is no machine '{machine}'"));
    }
    check_drop_items(&variant.drops, content).map_err(|message| format!("'drops': {message}"))
}

/// Seconds an item burns: above 0.
pub(crate) fn check_fuel(seconds: f32) -> Result<(), String> {
    if seconds.is_finite() && seconds > 0.0 {
        return Ok(());
    }
    Err(format!("'fuel' must be above 0 seconds, found {seconds}"))
}
