# Crafting

Players make items from other items in a 3x3 crafting grid, like Minecraft's. Every recipe is one JSON file in `definitions/recipes/`. The server runs crafting (`spacetimedb/src/crafting/`); the game only shows the grid, the recipes and the queue, and sends requests.

## The recipe file

A recipe is shaped (its items drawn in the grid) or shapeless (its items in any cells).

```json
{
  "id": "voxeltech:torch",
  "station": "hand",
  "pattern": ["C", "P"],
  "key": { "C": "voxeltech:ore/coal", "P": "#c:planks" },
  "result": { "item": "voxeltech:torch", "count": 4 },
  "seconds": 1
}
```

```json
{
  "id": "voxeltech:sandstone",
  "station": "hand",
  "ingredients": [{ "item": "voxeltech:sand", "count": 4 }],
  "result": { "item": "voxeltech:sandstone", "count": 1 },
  "seconds": 2
}
```

| Field | Meaning |
| --- | --- |
| `id` | `namespace:name`, unique among recipes. Base game recipes use `voxeltech:`. |
| `station` | Where it is made. Only `hand` exists: in the player's own grid, anywhere. |
| `pattern` | Shaped: 1 to 3 rows, each with the same 1 to 3 characters. A space is an empty cell; any other character is a key. The first and last row and column each hold an item (no empty edges). |
| `key` | Shaped: each character of `pattern` and the item it stands for, or `#` and an item tag's ID for any of its items (`#c:planks`). Every key is used in `pattern`. |
| `ingredients` | Shapeless: items (or `#` and an item tag's ID) and counts, each once. A count of N means N cells holding that item; 1 to 9 cells in all. |
| `result` | The one item one craft makes, and how many. |
| `seconds` | How long one craft takes, from 0 to 600. |

A recipe has `pattern` and `key`, or `ingredients`, never both. An item is an item file's ID or a block variant's ID (`voxeltech:log/oak`, or `voxeltech:torch` for a block without variants). A tag (`#c:planks`, [tags.md](tags.md)) takes any of its items, so the torch above takes every kind of planks, and cells may mix kinds (one oak and one birch plank make sticks): filling the grid for the recipe gives each cell one of the tag's items, the kind you carry most first, each queued craft remembers which items it took (`craft_job_item`), and cancelling gives those back. Check the files with `blocktool validate`, then publish and run `sync_content` (see `AGENTS.md`).

A new station (a workbench, a furnace) is a new `Station` variant in `crates/content/src/recipes/` and its check in `spacetimedb/src/crafting/mod.rs` (`check_station`), such as standing next to one.

## The grid

- Each player has a crafting grid: a container of kind `CraftingGrid` with 9 slots, row by row from the top left. It is created when they connect, like the backpack and hotbar. `move_stack`, `split_stack` and `quick_move` work on it like on any container; a quick move from the grid goes to the backpack, or the hotbar when the backpack is full.
- What the grid holds decides the recipe (`Content::match_grid` in `crates/content`, which the server and the game share). A shaped recipe matches when its drawing sits anywhere in the grid where it fits, never mirrored, and every other cell is empty: the torch above is coal over planks in any column. A shapeless recipe matches when the occupied cells hold exactly its items, each counted once per cell, in any cells. When several recipes match, the first in ID order wins; `blocktool validate` refuses a recipe whose own items, laid as `fill_grid` lays them, make another recipe, so filling the grid for a recipe always makes that recipe.
- Each craft takes one item from every occupied cell, so a grid allows as many crafts as its smallest stack, up to 64 (`crafts_allowed`).

## The queue

- `craft_grid(all)` matches the caller's grid and queues one craft, or with `all` as many as the grid allows. It takes the items of all those crafts from the grid at once and adds one job at the end of the player's queue. It is refused, taking nothing, when the grid makes nothing.
- A player's jobs run one after another, in `position` order. Only the first job has a `done_at`: when its craft in progress is done. A scheduled timer (`craft_timer`, calling `finish_craft`) gives the result with `give_items` (hotbar first, then backpack), then starts the next craft or the next job.
- When the result does not fit, the job keeps it and tries again every second; nothing is lost. `done_at` then stays in the past.
- `cancel_craft(job)` gives back the items of the crafts not made yet (the one in progress included) and removes the job; the next job starts at once. It is refused when they do not fit.
- Crafting goes on while the player is offline.

## Filling and emptying the grid

- `fill_grid(recipe, all)` first puts what is in the grid back in the backpack, then the hotbar; it is refused when that does not fit. Then it moves the recipe's items from the backpack (first) and the hotbar into the grid: a shaped recipe's drawing at the top left, a shapeless recipe's items in the first cells in order. One set, or with `all` as many sets as the player carries, each cell up to one full stack. It is refused, changing nothing, when the player lacks even one set.
- `empty_grid()` puts what is in the grid back in the backpack, then the hotbar; what does not fit stays in the grid. It is for the inventory to send when it closes.
- An item removed from the definitions stays where it is in the grid: both send back everything else, and `fill_grid` is then refused while it remains.

## Tables and reducers

| Name | What |
| --- | --- |
| `container` with kind `CraftingGrid` | The caller's crafting grid; its stacks are `item_stack` rows like any container's. |
| `my_craft_job` (view) | The caller's jobs: `id`, `owner`, `recipe`, `remaining` (crafts left, counting the one in progress), `position`, `done_at` (`Option<Timestamp>`). The `craft_job` table itself is private. |
| `my_bookmark` (view) | The caller's bookmarks: `id`, `owner`, `kind` (`Item` or `Recipe`), `target` (the item's or recipe's ID), `position`. |
| `craft_grid(all)`, `fill_grid(recipe, all)`, `empty_grid()`, `cancel_craft(job)` | See above. |
| `add_bookmark(kind, target)`, `remove_bookmark(kind, target)` | Pins or unpins an item or recipe. It must exist; at most 64 per player, no duplicates. |
| `split_stack(container, slot)` | Moves half a stack (rounded down) to the first empty slot of the same container, or of the other one the player carries (backpack or hotbar) when that one is full; from a full crafting grid, to the backpack. |

The game reads recipes and matches the grid through the bridge (`vt_recipe`, `vt_recipe_ingredient`, `vt_recipe_cell`, `vt_match_grid` in `crates/bridge/include/voxeltech_bridge.h`), wrapped by `FVoxelGameplayCore::Recipes` and `MatchGrid`; `UVoxelCraftingSubsystem` sends `CraftGrid`, `FillGrid` and `EmptyGrid`.

`position` is also a SQL function name: quote it in `spacetime sql` (`WHERE "position" = 1`). Over the CLI, a `kind` is written `'{"item":{}}'` or `'{"recipe":{}}'`.
