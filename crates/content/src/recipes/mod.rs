//! Recipes: how items are made from other items in the 3x3 crafting grid. A
//! new recipe is one file in `definitions/recipes/`; a new place to craft (a
//! workbench) is a new `Station`. The server runs crafting
//! (`spacetimedb/src/crafting/`); the server and the game match the grid here.

mod grid;
mod ingredient;
mod recipe;
mod shape;

pub use grid::{GRID_CELLS, GRID_SIDE, GridItems, MOST_CRAFTS, crafts_allowed};
pub(crate) use recipe::{check_hidden_recipes, parse_recipe};
pub use recipe::{ItemCount, Recipe, Station};
pub use ingredient::Ingredient;
pub use shape::{GridPattern, IngredientCount, RecipeShape};
