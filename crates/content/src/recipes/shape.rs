//! Where a recipe's items go in the crafting grid: a drawn pattern, or items
//! in any cells. Each occupied cell gives one item per craft. A cell takes one
//! item or any item of a tag (`Ingredient`).

use std::collections::BTreeMap;
use std::iter;

use super::grid::{GRID_CELLS, GRID_SIDE, GridItems};
use super::ingredient::Ingredient;
use super::recipe::ItemCount;
use crate::Content;

#[derive(Debug)]
pub enum RecipeShape {
    /// Items laid out as drawn, anywhere in the grid where the drawing fits (never mirrored).
    Shaped(GridPattern),
    /// Items in any cells: an ingredient with count N fills N cells.
    Shapeless(Vec<IngredientCount>),
}

/// An ingredient of a shapeless recipe and how many cells it fills.
#[derive(Debug)]
pub struct IngredientCount {
    pub ingredient: Ingredient,
    pub count: u32,
}

/// A drawing of 1 to 3 rows of 1 to 3 cells, with an item in its first and
/// last row and column.
#[derive(Debug)]
pub struct GridPattern {
    pub width: usize,
    pub height: usize,
    /// Row by row from the top left: what each cell takes, or `None` where it stays empty.
    pub cells: Vec<Option<Ingredient>>,
}

/// What each cell of the grid takes, row by row from the top left.
pub(crate) type GridIngredients<'a> = [Option<&'a Ingredient>; GRID_CELLS];

impl RecipeShape {
    /// Whether the grid holds exactly what one craft of this shape uses.
    pub fn matches(&self, grid: &GridItems) -> bool {
        match self {
            RecipeShape::Shaped(pattern) => pattern.offsets().any(|(column, row)| fits(&pattern.placed(column, row), grid)),
            RecipeShape::Shapeless(_) => {
                let items: Vec<&str> = grid.iter().flatten().copied().collect();
                let slots: Vec<&Ingredient> = self.cells().into_iter().flatten().collect();
                items.len() == slots.len() && assign(&items, &slots, &mut vec![false; slots.len()], |slot, item| slot.accepts(item))
            }
        }
    }

    /// Whether some grid that `filled` describes (each cell holding any item its ingredient takes) makes this shape.
    pub(crate) fn could_take(&self, filled: &GridIngredients) -> bool {
        match self {
            RecipeShape::Shaped(pattern) => pattern.offsets().any(|(column, row)| overlaps(&pattern.placed(column, row), filled)),
            RecipeShape::Shapeless(_) => {
                let given: Vec<&Ingredient> = filled.iter().flatten().copied().collect();
                let slots: Vec<&Ingredient> = self.cells().into_iter().flatten().collect();
                given.len() == slots.len() && assign(&given, &slots, &mut vec![false; slots.len()], |slot, given| shares_item(slot, given))
            }
        }
    }

    /// What each cell takes when the grid is filled for this recipe: a drawing at the top left, shapeless
    /// ingredients in the first cells in order.
    pub fn cells(&self) -> GridIngredients<'_> {
        match self {
            RecipeShape::Shaped(pattern) => pattern.placed(0, 0),
            RecipeShape::Shapeless(ingredients) => {
                let slots = ingredients.iter().flat_map(|entry| iter::repeat_n(&entry.ingredient, entry.count as usize));
                let mut grid = [None; GRID_CELLS];
                for (cell, ingredient) in grid.iter_mut().zip(slots) {
                    *cell = Some(ingredient);
                }
                grid
            }
        }
    }

    /// What one craft uses: each ingredient once, with how many cells take it, in layout order.
    pub fn ingredients(&self) -> Vec<(&Ingredient, u32)> {
        let mut counts: Vec<(&Ingredient, u32)> = Vec::new();
        for ingredient in self.cells().into_iter().flatten() {
            match counts.iter_mut().find(|(known, _)| known.label() == ingredient.label()) {
                Some((_, count)) => *count += 1,
                None => counts.push((ingredient, 1)),
            }
        }
        counts
    }
}

impl GridPattern {
    /// Every (column, row) of the grid where the drawing's top left can go.
    fn offsets(&self) -> impl Iterator<Item = (usize, usize)> + '_ {
        (0..=GRID_SIDE - self.height).flat_map(move |row| (0..=GRID_SIDE - self.width).map(move |column| (column, row)))
    }

    /// The grid taking the drawing with its top left at (column, row), and nothing else.
    fn placed(&self, column: usize, row: usize) -> GridIngredients<'_> {
        let mut grid = [None; GRID_CELLS];
        for (index, ingredient) in self.cells.iter().enumerate() {
            grid[(row + index / self.width) * GRID_SIDE + column + index % self.width] = ingredient.as_ref();
        }
        grid
    }
}

/// Whether every cell holds what it takes, and the empty ones nothing.
fn fits(wanted: &GridIngredients, grid: &GridItems) -> bool {
    wanted.iter().zip(grid).all(|(wanted, item)| match (wanted, item) {
        (None, None) => true,
        (Some(ingredient), Some(item)) => ingredient.accepts(item),
        _ => false,
    })
}

/// Whether every cell of `filled` can hold something its wanted ingredient takes, and the empty ones match.
fn overlaps(wanted: &GridIngredients, filled: &GridIngredients) -> bool {
    wanted.iter().zip(filled).all(|(wanted, filled)| match (wanted, filled) {
        (None, None) => true,
        (Some(wanted), Some(filled)) => shares_item(wanted, filled),
        _ => false,
    })
}

fn shares_item(one: &Ingredient, other: &Ingredient) -> bool {
    one.items().iter().any(|item| other.accepts(item))
}

/// Whether each thing can go to its own slot that `fits` it (at most 9 of each, so trying them all is cheap).
pub(super) fn assign<S, T: Copy>(things: &[T], slots: &[S], used: &mut [bool], fits: impl Fn(&S, T) -> bool + Copy) -> bool {
    let Some((&thing, rest)) = things.split_first() else { return true };
    for slot in 0..slots.len() {
        if !used[slot] && fits(&slots[slot], thing) {
            used[slot] = true;
            if assign(rest, slots, used, fits) {
                return true;
            }
            used[slot] = false;
        }
    }
    false
}

/// A recipe file's shape: `pattern` with `key` (shaped), or `ingredients` (shapeless).
pub(super) fn parse_shape(
    pattern: Option<Vec<String>>,
    key: Option<BTreeMap<char, String>>,
    ingredients: Option<Vec<ItemCount>>,
    content: &Content,
) -> Result<RecipeShape, String> {
    match (pattern, key, ingredients) {
        (Some(pattern), Some(key), None) => parse_pattern(&pattern, &key, content).map(RecipeShape::Shaped),
        (None, None, Some(ingredients)) => parse_ingredients(&ingredients, content).map(RecipeShape::Shapeless),
        (Some(_), None, _) | (None, Some(_), _) => Err("'pattern' and 'key' go together: give both or neither".to_string()),
        (Some(_), Some(_), Some(_)) => Err("give 'pattern' and 'key' (shaped) or 'ingredients' (shapeless), not both".to_string()),
        (None, None, None) => Err("give 'pattern' and 'key' (shaped) or 'ingredients' (shapeless)".to_string()),
    }
}

fn parse_pattern(rows: &[String], key: &BTreeMap<char, String>, content: &Content) -> Result<GridPattern, String> {
    let width = pattern_width(rows)?;
    let key = parse_key(rows, key, content)?;
    let cells = rows.iter().flat_map(|row| row.chars()).map(|symbol| cell_ingredient(symbol, &key)).collect::<Result<Vec<_>, _>>()?;
    let pattern = GridPattern { width, height: rows.len(), cells };
    check_edges(&pattern)?;
    Ok(pattern)
}

/// 1 to 3 rows, all with the same 1 to 3 characters.
fn pattern_width(rows: &[String]) -> Result<usize, String> {
    if !(1..=GRID_SIDE).contains(&rows.len()) {
        return Err(format!("'pattern' must have 1 to {GRID_SIDE} rows, found {}", rows.len()));
    }
    let width = rows[0].chars().count();
    if !(1..=GRID_SIDE).contains(&width) || rows.iter().any(|row| row.chars().count() != width) {
        return Err(format!("every row of 'pattern' must have the same 1 to {GRID_SIDE} characters (a space for an empty cell)"));
    }
    Ok(width)
}

/// Every key is one character other than a space, used in the pattern, naming an item or an item tag.
fn parse_key(rows: &[String], key: &BTreeMap<char, String>, content: &Content) -> Result<BTreeMap<char, Ingredient>, String> {
    let mut parsed = BTreeMap::new();
    for (symbol, text) in key {
        if *symbol == ' ' {
            return Err("a space is an empty cell: it cannot be in 'key'".to_string());
        }
        if !rows.iter().any(|row| row.contains(*symbol)) {
            return Err(format!("'{symbol}' in 'key' is not used in 'pattern'"));
        }
        parsed.insert(*symbol, Ingredient::parse(text, content).map_err(|message| format!("'{symbol}' in 'key': {message}"))?);
    }
    Ok(parsed)
}

/// What a pattern character stands for; a space is an empty cell.
fn cell_ingredient(symbol: char, key: &BTreeMap<char, Ingredient>) -> Result<Option<Ingredient>, String> {
    if symbol == ' ' {
        return Ok(None);
    }
    key.get(&symbol).cloned().map(Some).ok_or_else(|| format!("'{symbol}' in 'pattern' is not in 'key'"))
}

/// An empty first or last row or column would keep the drawing out of places it seems to fit.
fn check_edges(pattern: &GridPattern) -> Result<(), String> {
    let (width, height) = (pattern.width, pattern.height);
    let filled = |column: usize, row: usize| pattern.cells[row * width + column].is_some();
    let rows = [0, height - 1].into_iter().all(|row| (0..width).any(|column| filled(column, row)));
    let columns = [0, width - 1].into_iter().all(|column| (0..height).any(|row| filled(column, row)));
    if !(rows && columns) {
        return Err("'pattern' has an empty row or column at its edge: remove it".to_string());
    }
    Ok(())
}

/// Each item or tag once, counting the grid cells it fills: 1 to 9 cells in all.
fn parse_ingredients(entries: &[ItemCount], content: &Content) -> Result<Vec<IngredientCount>, String> {
    let cells: u64 = entries.iter().map(|entry| u64::from(entry.count)).sum();
    if !(1..=GRID_CELLS as u64).contains(&cells) {
        return Err(format!("'ingredients' must fill 1 to {GRID_CELLS} grid cells (one per item counted), found {cells}"));
    }
    let mut parsed = Vec::new();
    for (index, entry) in entries.iter().enumerate() {
        let ingredient = parse_ingredient(entry, &entries[..index], content).map_err(|message| format!("ingredient {}: {message}", index + 1))?;
        parsed.push(IngredientCount { ingredient, count: entry.count });
    }
    Ok(parsed)
}

fn parse_ingredient(entry: &ItemCount, earlier: &[ItemCount], content: &Content) -> Result<Ingredient, String> {
    let ingredient = Ingredient::parse(&entry.item, content)?;
    if entry.count == 0 {
        return Err("'count' must be at least 1 (the grid cells it fills)".to_string());
    }
    if earlier.iter().any(|known| known.item == entry.item) {
        return Err(format!("'{}' is listed twice in 'ingredients': list it once with the total count", entry.item));
    }
    Ok(ingredient)
}
