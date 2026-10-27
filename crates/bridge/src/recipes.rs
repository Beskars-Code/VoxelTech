//! Recipes for the game's screens: what each one uses, makes, where, and how
//! its items lie in the crafting grid; which recipe the grid makes; and what
//! machines (a furnace) make. The server crafts and runs machines; the game
//! only shows recipes and asks for crafts.

use std::ptr;

use content::{GRID_CELLS, GridItems, ItemCount, MachineRecipe, Recipe, RecipeShape, Station, crafts_allowed};

use crate::gameplay::VtGameplay;
use crate::{VtText, borrowed, slice, text};

/// Some number of one item.
#[repr(C)]
pub struct VtItemCount {
    item: VtText,
    count: u32,
}

#[repr(C)]
pub struct VtRecipe {
    id: VtText,
    /// Where it is made, such as "hand".
    station: VtText,
    /// How long one craft takes.
    seconds: f32,
    /// What one craft makes.
    result: VtItemCount,
    /// What one craft uses, each item once with how many grid cells hold it, for both shapes.
    ingredient_count: u32,
    /// Laid out as drawn (`vt_recipe_cell`), rather than in any cells.
    shaped: bool,
    /// The drawing's columns and rows, 1 to 3; 0 when shapeless.
    width: u32,
    height: u32,
}

/// How many recipes the game has.
///
/// # Safety
/// `gameplay` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_recipe_count(gameplay: *const VtGameplay) -> u32 {
    unsafe { &*gameplay }.content.recipes().count() as u32
}

/// Recipe N, in ID order. Its texts live as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live and `index` below the recipe count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_recipe(gameplay: *const VtGameplay, index: u32, out: *mut VtRecipe) {
    let recipe = recipe(unsafe { &*gameplay }, index);
    let station = station_name(recipe.station);
    let (width, height) = match &recipe.shape {
        RecipeShape::Shaped(pattern) => (pattern.width as u32, pattern.height as u32),
        RecipeShape::Shapeless(_) => (0, 0),
    };
    unsafe {
        *out = VtRecipe {
            id: borrowed(recipe.id.as_str()),
            station: borrowed(station),
            seconds: recipe.seconds,
            result: item_count(&recipe.result),
            ingredient_count: recipe.shape.ingredients().len() as u32,
            shaped: width > 0,
            width,
            height,
        }
    };
}

/// Ingredient N of recipe `index`: an item one craft uses, or `#` and an item tag's ID for any of its items
/// (`vt_tag_member`), and how many grid cells hold it. Its text lives as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live, `index` below the recipe count and `ingredient` below its ingredient count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_recipe_ingredient(gameplay: *const VtGameplay, index: u32, ingredient: u32) -> VtItemCount {
    let (ingredient, count) = recipe(unsafe { &*gameplay }, index).shape.ingredients()[ingredient as usize];
    VtItemCount { item: borrowed(ingredient.label()), count }
}

/// Cell N of a shaped recipe's drawing, row by row from the top left: its
/// item (or `#` and an item tag's ID), or an empty text for an empty cell (and for any cell of a shapeless
/// recipe). Its text lives as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live and `index` below the recipe count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_recipe_cell(gameplay: *const VtGameplay, index: u32, cell: u32) -> VtText {
    let item = match &recipe(unsafe { &*gameplay }, index).shape {
        RecipeShape::Shaped(pattern) => pattern.cells.get(cell as usize).and_then(Option::as_ref).map(|ingredient| ingredient.label()),
        RecipeShape::Shapeless(_) => None,
    };
    borrowed(item.unwrap_or(""))
}

/// The recipe the crafting grid makes, as its index in ID order, or -1. The
/// grid's 9 cells go row by row from the top left: `items` holds each cell's
/// item ID (an empty text for an empty cell) and `counts` how many it holds.
/// `out_crafts` gets how many crafts the grid allows, 0 when it makes nothing.
///
/// # Safety
/// `gameplay` must be live, `items` and `counts` must each hold 9 values, and
/// each text must point at live UTF-8 bytes of its length.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_match_grid(gameplay: *const VtGameplay, items: *const VtText, counts: *const u32, out_crafts: *mut u32) -> i32 {
    let content = &unsafe { &*gameplay }.content;
    let names: Vec<String> = unsafe { slice(items, GRID_CELLS) }.iter().map(|item| unsafe { text(item) }).collect();
    let counts = unsafe { slice(counts, GRID_CELLS) };
    let grid: GridItems = std::array::from_fn(|cell| Some(names[cell].as_str()).filter(|name| !name.is_empty()));
    let found = content.match_grid(&grid).and_then(|found| content.recipes().position(|recipe| ptr::eq(recipe, found)));
    let occupied = grid.iter().zip(counts).filter(|(item, _)| item.is_some()).map(|(_, count)| *count);
    unsafe { *out_crafts = found.map_or(0, |_| crafts_allowed(occupied)) };
    found.map_or(-1, |index| index as i32)
}

fn recipe(gameplay: &VtGameplay, index: u32) -> &Recipe {
    gameplay.content.recipes().nth(index as usize).expect("recipe index in range")
}

fn item_count(count: &ItemCount) -> VtItemCount {
    VtItemCount { item: borrowed(&count.item), count: count.count }
}


fn station_name(station: Station) -> &'static str {
    match station {
        Station::Hand => "hand",
        Station::Workbench => "workbench",
    }
}

#[repr(C)]
pub struct VtMachineRecipe {
    id: VtText,
    /// The machine that makes it: its ID and name.
    machine: VtText,
    machine_name: VtText,
    /// How long one run takes.
    seconds: f32,
    /// What one run takes (each in its own input slot) and makes (each in its own output slot).
    input_count: u32,
    output_count: u32,
}

/// How many machine recipes the game has.
///
/// # Safety
/// `gameplay` must be live.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_machine_recipe_count(gameplay: *const VtGameplay) -> u32 {
    unsafe { &*gameplay }.content.machine_recipes().count() as u32
}

/// Machine recipe N, in ID order. Its texts live as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live and `index` below the machine recipe count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_machine_recipe(gameplay: *const VtGameplay, index: u32, out: *mut VtMachineRecipe) {
    let gameplay = unsafe { &*gameplay };
    let recipe = machine_recipe(gameplay, index);
    let machine = gameplay.content.machine(recipe.machine.as_str()).expect("checked at load");
    unsafe {
        *out = VtMachineRecipe {
            id: borrowed(recipe.id.as_str()),
            machine: borrowed(machine.id.as_str()),
            machine_name: borrowed(&machine.name),
            seconds: recipe.seconds,
            input_count: recipe.inputs.len() as u32,
            output_count: recipe.outputs.len() as u32,
        }
    };
}

/// Input N of machine recipe `index`: an item, or `#` and an item tag's ID for any of its items, and how many one
/// run takes. Its text lives as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live, `index` below the machine recipe count and `input` below its input count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_machine_recipe_input(gameplay: *const VtGameplay, index: u32, input: u32) -> VtItemCount {
    let input = &machine_recipe(unsafe { &*gameplay }, index).inputs[input as usize];
    VtItemCount { item: borrowed(input.ingredient.label()), count: input.count }
}

/// Output N of machine recipe `index`: an item and how many one run makes. Its text lives as long as `gameplay`.
///
/// # Safety
/// `gameplay` must be live, `index` below the machine recipe count and `output` below its output count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_machine_recipe_output(gameplay: *const VtGameplay, index: u32, output: u32) -> VtItemCount {
    item_count(&machine_recipe(unsafe { &*gameplay }, index).outputs[output as usize])
}

fn machine_recipe(gameplay: &VtGameplay, index: u32) -> &MachineRecipe {
    gameplay.content.machine_recipes().nth(index as usize).expect("machine recipe index in range")
}
