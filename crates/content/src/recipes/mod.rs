//! Recipes: how items are made from other items, in the 3x3 crafting grid
//! (`Recipe`) or in a machine (`MachineRecipe`, a furnace's smelting). A new
//! recipe is one file in `definitions/recipes/`; a new place to craft is a new
//! `Station`. The server runs crafting (`spacetimedb/src/crafting/`) and
//! machines; the server and the game match the grid and machines here. The two
//! kinds never mix: the grid matches only grid recipes, a machine only its own.

mod grid;
mod ingredient;
mod machine_recipe;
mod recipe;
mod shape;

pub use grid::{GRID_CELLS, GRID_SIDE, GridItems, MOST_CRAFTS, crafts_allowed};
pub(crate) use machine_recipe::{check_hidden_machine_recipes, make_machine_recipe};
pub use machine_recipe::MachineRecipe;
pub(crate) use recipe::{RecipeOfFile, check_hidden_recipes, make_shaped, parse_recipe};
pub use recipe::{ItemCount, Recipe, Station};
pub use ingredient::Ingredient;
pub(crate) use ingredient::check_no_tool_ingredients;
pub use shape::{GridPattern, IngredientCount, RecipeShape};
