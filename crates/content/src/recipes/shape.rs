//! Where a recipe's items go in the crafting grid: a drawn pattern, or items
//! in any cells. Each occupied cell gives one item per craft.

use std::collections::BTreeMap;
use std::iter;

use super::grid::{GRID_CELLS, GRID_SIDE, GridItems};
use super::recipe::ItemCount;
use crate::Content;

#[derive(Debug)]
pub enum RecipeShape {
    /// Items laid out as drawn, anywhere in the grid where the drawing fits (never mirrored).
    Shaped(GridPattern),
    /// Items in any cells: an ingredient with count N fills N cells.
    Shapeless(Vec<ItemCount>),
}

/// A drawing of 1 to 3 rows of 1 to 3 cells, with an item in its first and
/// last row and column.
#[derive(Debug)]
pub struct GridPattern {
    pub width: usize,
    pub height: usize,
    /// Row by row from the top left: each cell's item, or `None` where it stays empty.
    pub cells: Vec<Option<String>>,
}

impl RecipeShape {
    /// Whether the grid holds exactly what one craft of this shape uses.
    pub fn matches(&self, grid: &GridItems) -> bool {
        match self {
            RecipeShape::Shaped(pattern) => pattern.offsets().any(|(column, row)| pattern.placed(column, row) == *grid),
            RecipeShape::Shapeless(_) => sorted_items(&self.layout()) == sorted_items(grid),
        }
    }

    /// Where one set of the items goes when the grid is filled for this
    /// recipe: a drawing at the top left, shapeless items in the first cells in order.
    pub fn layout(&self) -> GridItems<'_> {
        match self {
            RecipeShape::Shaped(pattern) => pattern.placed(0, 0),
            RecipeShape::Shapeless(ingredients) => {
                let items = ingredients.iter().flat_map(|ingredient| iter::repeat_n(ingredient.item.as_str(), ingredient.count as usize));
                let mut grid = [None; GRID_CELLS];
                for (cell, item) in grid.iter_mut().zip(items) {
                    *cell = Some(item);
                }
                grid
            }
        }
    }

    /// What one craft uses: each item once, with how many cells hold it, in layout order.
    pub fn ingredients(&self) -> Vec<(&str, u32)> {
        let mut counts: Vec<(&str, u32)> = Vec::new();
        for item in self.layout().into_iter().flatten() {
            match counts.iter_mut().find(|(known, _)| *known == item) {
                Some((_, count)) => *count += 1,
                None => counts.push((item, 1)),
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

    /// The grid holding the drawing with its top left at (column, row), and nothing else.
    fn placed(&self, column: usize, row: usize) -> GridItems<'_> {
        let mut grid = [None; GRID_CELLS];
        for (index, item) in self.cells.iter().enumerate() {
            grid[(row + index / self.width) * GRID_SIDE + column + index % self.width] = item.as_deref();
        }
        grid
    }
}

fn sorted_items<'a>(grid: &GridItems<'a>) -> Vec<&'a str> {
    let mut items: Vec<&str> = grid.iter().flatten().copied().collect();
    items.sort_unstable();
    items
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
        (None, None, Some(ingredients)) => check_ingredients(&ingredients, content).map(|()| RecipeShape::Shapeless(ingredients)),
        (Some(_), None, _) | (None, Some(_), _) => Err("'pattern' and 'key' go together: give both or neither".to_string()),
        (Some(_), Some(_), Some(_)) => Err("give 'pattern' and 'key' (shaped) or 'ingredients' (shapeless), not both".to_string()),
        (None, None, None) => Err("give 'pattern' and 'key' (shaped) or 'ingredients' (shapeless)".to_string()),
    }
}

fn parse_pattern(rows: &[String], key: &BTreeMap<char, String>, content: &Content) -> Result<GridPattern, String> {
    let width = pattern_width(rows)?;
    check_key(rows, key, content)?;
    let cells = rows.iter().flat_map(|row| row.chars()).map(|symbol| cell_item(symbol, key)).collect::<Result<Vec<_>, _>>()?;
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

/// Every key is one character other than a space, used in the pattern, naming an item.
fn check_key(rows: &[String], key: &BTreeMap<char, String>, content: &Content) -> Result<(), String> {
    for (symbol, item) in key {
        if *symbol == ' ' {
            return Err("a space is an empty cell: it cannot be in 'key'".to_string());
        }
        if !rows.iter().any(|row| row.contains(*symbol)) {
            return Err(format!("'{symbol}' in 'key' is not used in 'pattern'"));
        }
        content.item(item).ok_or_else(|| format!("'{symbol}' in 'key': there is no item '{item}'"))?;
    }
    Ok(())
}

/// The item a pattern character stands for; a space is an empty cell.
fn cell_item(symbol: char, key: &BTreeMap<char, String>) -> Result<Option<String>, String> {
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

/// Each item once, counting the grid cells it fills: 1 to 9 cells in all.
fn check_ingredients(ingredients: &[ItemCount], content: &Content) -> Result<(), String> {
    let cells: u64 = ingredients.iter().map(|ingredient| u64::from(ingredient.count)).sum();
    if !(1..=GRID_CELLS as u64).contains(&cells) {
        return Err(format!("'ingredients' must fill 1 to {GRID_CELLS} grid cells (one per item counted), found {cells}"));
    }
    for (index, ingredient) in ingredients.iter().enumerate() {
        check_ingredient(ingredient, &ingredients[..index], content).map_err(|message| format!("ingredient {}: {message}", index + 1))?;
    }
    Ok(())
}

fn check_ingredient(ingredient: &ItemCount, earlier: &[ItemCount], content: &Content) -> Result<(), String> {
    content.item(&ingredient.item).ok_or_else(|| format!("there is no item '{}'", ingredient.item))?;
    if ingredient.count == 0 {
        return Err("'count' must be at least 1 (the grid cells it fills)".to_string());
    }
    if earlier.iter().any(|known| known.item == ingredient.item) {
        return Err(format!("'{}' is listed twice in 'ingredients': list it once with the total count", ingredient.item));
    }
    Ok(())
}
