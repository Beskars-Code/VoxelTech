//! Filling the crafting grid for a recipe from what a player carries. A cell
//! taking a tag (`#c:planks`) gets one of its items, the kind carried most
//! first, so cells may mix kinds: one oak and one birch plank make sticks.

use std::collections::HashMap;

use content::{GRID_CELLS, GridItems, Ingredient, Recipe};
use spacetimedb::{Identity, ReducerContext};

use crate::definitions::content;
use crate::items::{CraftingGrid, count_carried, put_in_grid, take_carried};

/// How many of each item an ingredient could use a player carries.
type Carried<'a> = HashMap<&'a str, u32>;

/// Fills the grid with one set of the recipe, or with `all` as many sets as the player carries (each cell up to a
/// full stack). The grid must be empty. Refused, taking nothing, when they lack even one set.
pub(super) fn fill(ctx: &ReducerContext, player: Identity, recipe: &Recipe, all: bool) -> Result<(), String> {
    let mut carried = Carried::new();
    for (ingredient, _) in recipe.shape.ingredients() {
        for item in ingredient.items() {
            carried.insert(item, count_carried(ctx, player, item)?);
        }
    }
    let grid = CraftingGrid::of(ctx, player)?;
    let (layout, sets) = if all { most_that_fit(recipe, &carried, &grid)? } else { (choose(recipe, &mut carried.clone(), 1)?, 1) };
    let mut taken: Vec<(&str, u32)> = Vec::new();
    for item in layout.iter().flatten() {
        match taken.iter_mut().find(|(known, _)| known == item) {
            Some((_, count)) => *count += sets,
            None => taken.push((item, sets)),
        }
    }
    for (item, count) in taken {
        take_carried(ctx, player, item, count)?;
    }
    put_in_grid(ctx, player, &layout, sets)
}

/// The grid for as many sets as fit, from the most each ingredient alone allows down (ingredients sharing items, say
/// oak planks and `#c:planks`, fit fewer together), and how many; one set, refused when choosing, when none fits.
fn most_that_fit<'a>(recipe: &'a Recipe, carried: &Carried<'a>, grid: &CraftingGrid) -> Result<(GridItems<'a>, u32), String> {
    let most = most_sets(recipe, carried, grid);
    for sets in (2..=most).rev() {
        if let Ok(layout) = choose(recipe, &mut carried.clone(), sets) {
            return Ok((layout, sets));
        }
    }
    Ok((choose(recipe, &mut carried.clone(), 1)?, 1))
}

/// The item each cell gets for `sets` sets: for each cell, the ingredient's item carried most that still has `sets` left.
fn choose<'a>(recipe: &'a Recipe, carried: &mut Carried<'a>, sets: u32) -> Result<GridItems<'a>, String> {
    let mut layout: GridItems = [None; GRID_CELLS];
    for (cell, ingredient) in recipe.shape.cells().into_iter().enumerate() {
        let Some(ingredient) = ingredient else { continue };
        let item = most_left(ingredient, carried, sets).ok_or_else(|| format!("you do not carry enough {}", shown(ingredient)))?;
        *carried.get_mut(item).expect("counted above") -= sets;
        layout[cell] = Some(item);
    }
    Ok(layout)
}

/// The ingredient's item with the most left, among those with at least `sets` left (the first in ID order on a tie).
fn most_left<'a>(ingredient: &'a Ingredient, carried: &Carried<'a>, sets: u32) -> Option<&'a str> {
    let left = |item: &&'a str| carried.get(item).copied().unwrap_or(0);
    ingredient.items().iter().map(String::as_str).filter(|item| left(item) >= sets).rev().max_by_key(left)
}

/// The most sets a player carries, at least 1 (so lacking a set is refused when choosing): for each ingredient, the
/// most sets its cells can share among its items, each cell holding one kind, at most what one grid cell holds.
fn most_sets(recipe: &Recipe, carried: &Carried, grid: &CraftingGrid) -> u32 {
    let mut most = u32::MAX;
    for (ingredient, cells) in recipe.shape.ingredients() {
        let counts: Vec<u32> = ingredient.items().iter().map(|item| carried.get(item.as_str()).copied().unwrap_or(0)).collect();
        let stack = ingredient.items().iter().filter_map(|item| grid.slot_limit(item)).min().unwrap_or(1);
        let upper = (counts.iter().sum::<u32>() / cells).min(stack);
        let fits = |sets: u32| counts.iter().map(|count| count / sets).sum::<u32>() >= cells;
        most = most.min((1..=upper).rev().find(|&sets| fits(sets)).unwrap_or(0));
    }
    most.max(1)
}

/// An ingredient as a refusal names it: the item's name, or the tag's ID.
fn shown(ingredient: &Ingredient) -> String {
    match ingredient {
        Ingredient::Item(item) => content().item(item).map_or_else(|| item.clone(), |found| found.name.clone()),
        Ingredient::Tag { label, .. } => label.clone(),
    }
}
