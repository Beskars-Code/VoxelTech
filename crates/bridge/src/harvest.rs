//! What placed blocks need and do for the game: the tool a block wants, what
//! right click on it opens, and how long breaking it takes with what is held
//! (content's shared rules, which the server breaks blocks with).

use content::{BlockType, Hardness, Opens, Power, Tool, Variant, break_time, harvests};

use crate::gameplay::VtGameplay;
use crate::{VtText, borrowed, text};

/// What right click on a block opens, as `VtBlockUse::opens` passes it.
const OPENS_NOTHING: u8 = 0;
const OPENS_WORKBENCH: u8 = 1;
const OPENS_STORAGE: u8 = 2;
const OPENS_MACHINE: u8 = 3;

#[repr(C)]
pub struct VtBlockUse {
    /// The tool kind it wants (`pickaxe`), or an empty text when any tool does.
    harvest_tool: VtText,
    /// The harvest level that tool needs for it to drop; 0 when the tool only breaks it faster.
    harvest_level: u32,
    /// What right click opens: `VT_OPENS_NOTHING`, `_WORKBENCH`, `_STORAGE` or `_MACHINE`.
    opens: u8,
    /// Storage: how many slots.
    storage_slots: u32,
    /// A machine: its ID and name, and how many input, fuel and output slots it has.
    machine: VtText,
    machine_name: VtText,
    machine_inputs: u32,
    machine_fuel: u32,
    machine_outputs: u32,
}

/// Fills `out` and returns true for a palette number holding a known variant (false for air).
///
/// # Safety
/// `gameplay` must be live and `out` writable. Its texts live as long as `gameplay`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_block_use(gameplay: *const VtGameplay, number: u16, out: *mut VtBlockUse) -> bool {
    let gameplay = unsafe { &*gameplay };
    let Some((_, variant)) = placed(gameplay, number) else { return false };
    let mut block_use = VtBlockUse {
        harvest_tool: borrowed(variant.harvest.as_ref().map_or("", |harvest| harvest.tool.as_str())),
        harvest_level: variant.harvest.as_ref().map_or(0, |harvest| harvest.level),
        opens: OPENS_NOTHING,
        storage_slots: 0,
        machine: borrowed(""),
        machine_name: borrowed(""),
        machine_inputs: 0,
        machine_fuel: 0,
        machine_outputs: 0,
    };
    match &variant.opens {
        None => {}
        Some(Opens::Workbench) => block_use.opens = OPENS_WORKBENCH,
        Some(Opens::Storage(slots)) => (block_use.opens, block_use.storage_slots) = (OPENS_STORAGE, *slots),
        Some(Opens::Machine(id)) => {
            let machine = gameplay.content.machine(id.as_str()).expect("checked at load");
            let Power::Fuel(fuel) = machine.power;
            block_use.opens = OPENS_MACHINE;
            (block_use.machine, block_use.machine_name) = (borrowed(machine.id.as_str()), borrowed(&machine.name));
            (block_use.machine_inputs, block_use.machine_fuel, block_use.machine_outputs) = (machine.inputs, fuel, machine.outputs);
        }
    }
    unsafe { *out = block_use };
    true
}

/// Seconds breaking the block at palette number `number` takes in survival holding item `item` (an empty text for an
/// empty hand): below 0 when it never breaks, 0 for air.
///
/// # Safety
/// `gameplay` must be live and `item` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_break_seconds(gameplay: *const VtGameplay, number: u16, item: VtText) -> f32 {
    let gameplay = unsafe { &*gameplay };
    let Some((block, variant)) = placed(gameplay, number) else { return 0.0 };
    match break_time(block.hardness, variant.harvest.as_ref(), held_tool(gameplay, &item)) {
        Hardness::Seconds(seconds) => seconds,
        Hardness::Unbreakable(_) => -1.0,
    }
}

/// Whether breaking the block at palette number `number` holding item `item` (an empty text for an empty hand) gives
/// its drops: false when it needs a better tool, and for air.
///
/// # Safety
/// `gameplay` must be live and `item` must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_harvests(gameplay: *const VtGameplay, number: u16, item: VtText) -> bool {
    let gameplay = unsafe { &*gameplay };
    placed(gameplay, number).is_some_and(|(_, variant)| harvests(variant.harvest.as_ref(), held_tool(gameplay, &item)))
}

/// The block type and variant at a palette number, `None` for air and variants missing from the definitions.
fn placed(gameplay: &VtGameplay, number: u16) -> Option<(&BlockType, &Variant)> {
    let id = gameplay.variants.get(usize::from(number)).filter(|id| !id.is_empty())?;
    let block = gameplay.content.block_of(id)?;
    Some((block, block.variants.iter().find(|variant| variant.id.as_str() == id)?))
}

/// The tool an item is, `None` for an empty hand or an item that is not a tool.
fn held_tool<'a>(gameplay: &'a VtGameplay, item: &VtText) -> Option<&'a Tool> {
    gameplay.content.item(&unsafe { text(item) })?.tool.as_ref()
}
