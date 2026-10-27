# Crafting

Players make items from other items in a 3x3 crafting grid, like Minecraft's. Every recipe is one JSON file in `definitions/recipes/`, or comes from a material ([materials.md](materials.md): tool recipes and furnace smelting). A recipe file with `machine` is a machine's recipe instead, such as a furnace's (see [Machine recipes](#machine-recipes)). The server runs crafting (`spacetimedb/src/crafting/`); the game only shows the grid, the recipes and the queue, and sends requests.

## The recipe file

A recipe is shaped (its items drawn in the grid) or shapeless (its items in any cells).

```json
{
  "id": "voxeltech:torch",
  "station": "hand",
  "pattern": ["C", "P"],
  "key": { "C": "#c:coal", "P": "#c:planks" },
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
| `station` | Where it is made. `hand`: in the player's own grid, anywhere, and at a workbench. `workbench`: only in a workbench's grid (a placed block with `"opens": "workbench"`). |
| `pattern` | Shaped: 1 to 3 rows, each with the same 1 to 3 characters. A space is an empty cell; any other character is a key. The first and last row and column each hold an item (no empty edges). |
| `key` | Shaped: each character of `pattern` and the item it stands for, or `#` and an item tag's ID for any of its items (`#c:planks`). Every key is used in `pattern`. |
| `ingredients` | Shapeless: items (or `#` and an item tag's ID) and counts, each once. A count of N means N cells holding that item; 1 to 9 cells in all. |
| `result` | The one item one craft makes, and how many. |
| `seconds` | How long one craft takes, from 0 to 600. |

A recipe has `pattern` and `key`, or `ingredients`, never both. An item is an item file's ID or a block variant's ID (`voxeltech:log/oak`, or `voxeltech:torch` for a block without variants). A tag (`#c:planks`, [tags.md](tags.md)) takes any of its items, so the torch above takes every kind of planks, and cells may mix kinds (one oak and one birch plank make sticks): filling the grid for the recipe gives each cell one of the tag's items, the kind you carry most first, each queued craft remembers which items it took (`craft_job_item`), and cancelling gives those back. Check the files with `blocktool validate`, then publish and run `sync_content` (see `AGENTS.md`).

No recipe, grid or machine, may take a tool or a tag holding one: filling the grid and giving back a cancelled craft do not keep a stack's wear, so loading refuses it ("tools cannot be ingredients yet: their wear would be lost").

A new station is a new `Station` variant in `crates/content/src/recipes/` and its check in `spacetimedb/src/crafting/mod.rs` (`check_station`). A `workbench` recipe crafts only when the request names a placed workbench within the player's reach ([Workbenches](#workbenches)).

## Machine recipes

A machine (a furnace) makes items from its input slots into its output slots over some seconds, burning fuel. Its recipes are recipe files with `machine` instead of `station` and a shape:

```json
{
  "id": "voxeltech:smelt_copper_ore",
  "machine": "voxeltech:furnace",
  "inputs": [{ "item": "voxeltech:ore/copper", "count": 1 }],
  "outputs": [{ "item": "voxeltech:copper_ingot", "count": 1 }],
  "seconds": 10
}
```

Inputs take items or `#` tags, like grid ingredients. Grid recipes and machine recipes share one set of IDs but never mix: the grid matches only grid recipes, a machine only its own (`Content::match_machine`). Materials make a furnace recipe for every ore that smelts into something. The formats, and the machines themselves (`definitions/machines/`), are in [materials.md](materials.md#machine-recipes-definitionsrecipes). The game lists them for the recipe browser through the bridge (`vt_machine_recipe_count`, `vt_machine_recipe`, `vt_machine_recipe_input`, `vt_machine_recipe_output`).

## The first hour

How a new player climbs from bare hands to iron tools. Each step needs only what the steps before it gave. Blocks that need a tool take 3 times as long without one and drop nothing ([blocks.md](blocks.md#harvest-drops-fuel-and-what-it-opens)).

1. **Wood.** Punch a log (about 2.5 s). In the inventory grid, one log makes 4 planks, 2 planks make 4 sticks, and 4 planks in a square make a workbench. Place the workbench and right click it for a 3x3 grid that makes workbench recipes too.
2. **Flint.** Dig gravel by hand (under 1 s); one block in four also drops a flint. Three flint over two sticks make a flint pickaxe in the inventory grid (flint axe, shovel and sword too).
3. **Stone.** With the flint pickaxe stone takes about 1 s and drops cobblestone; by hand it takes 7.5 s and drops nothing. Coal, copper and tin ore are level 1 and drop with it too.
4. **Workbench tools and the furnace.** At the workbench: stone tools (3 cobblestone for the head, sticks for the handle), a furnace (8 cobblestone in a ring) and a chest (8 planks in a ring).
5. **Smelting.** The furnace takes one input and some fuel (stick 5 s, planks and logs 15 s, coal and charcoal 80 s). It makes ingots from ore (10 s), stone from cobblestone, charcoal from a log, and cooked food from raw meat and eggs (8 s). Coal or charcoal and a plank make torches in the inventory grid.
6. **Copper and tin.** Smelt copper and tin ore into ingots. Copper tools are made at the workbench like stone ones.
7. **Bronze.** At the workbench, 3 copper ingots and 1 tin ingot make 4 bronze ingots. Bronze tools are level 2.
8. **Iron.** Iron ore, gold, silver and most other ores need level 2: mine iron ore with a bronze pickaxe, smelt it, then make iron tools at the workbench (3 iron ingots over 2 sticks for a pickaxe). Diamond, platinum, ilmenite and rutile are level 3 and wait for steel.

Animals drop what they carry when killed (raw meat, leather, wool, feathers, bones, pelts: [creatures.md](creatures.md#the-life-section)), so a pig gives pork to cook in the furnace.

## The grid

- Each player has a crafting grid: a container of kind `CraftingGrid` with 9 slots, row by row from the top left. It is created when they connect, like the backpack and hotbar. `move_stack`, `split_stack` and `quick_move` work on it like on any container; a quick move from the grid goes to the backpack, or the hotbar when the backpack is full.
- What the grid holds decides the recipe (`Content::match_grid` in `crates/content`, which the server and the game share). A shaped recipe matches when its drawing sits anywhere in the grid where it fits, never mirrored, and every other cell is empty: the torch above is coal over planks in any column. A shapeless recipe matches when the occupied cells hold exactly its items, each counted once per cell, in any cells. When several recipes match, the first in ID order wins; `blocktool validate` refuses a recipe whose own items, laid as `fill_grid` lays them, make another recipe, so filling the grid for a recipe always makes that recipe.
- Each craft takes one item from every occupied cell, so a grid allows as many crafts as its smallest stack, up to 64 (`crafts_allowed`).

## The queue

- `craft_grid(all, bench)` matches the caller's grid and queues one craft, or with `all` as many as the grid allows. It takes the items of all those crafts from the grid at once and adds one job at the end of the player's queue. It is refused, taking nothing, when the grid makes nothing.
- A player's jobs run one after another, in `position` order. Only the first job has a `done_at`: when its craft in progress is done. A scheduled timer (`craft_timer`, calling `finish_craft`) gives the result with `give_items` (hotbar first, then backpack), then starts the next craft or the next job.
- When the result does not fit, the job keeps it and tries again every second; nothing is lost. `done_at` then stays in the past.
- `cancel_craft(job)` gives back the items of the crafts not made yet (the one in progress included) and removes the job; the next job starts at once. It is refused when they do not fit.
- Crafting goes on while the player is offline.

## Filling and emptying the grid

- `fill_grid(recipe, all, bench)` first puts what is in the grid back in the backpack, then the hotbar; it is refused when that does not fit. Then it moves the recipe's items from the backpack (first) and the hotbar into the grid: a shaped recipe's drawing at the top left, a shapeless recipe's items in the first cells in order. One set, or with `all` as many sets as the player carries, each cell up to one full stack. It is refused, changing nothing, when the player lacks even one set.
- `empty_grid()` puts what is in the grid back in the backpack, then the hotbar; what does not fit stays in the grid. It is for the inventory to send when it closes.
- An item removed from the definitions stays where it is in the grid: both send back everything else, and `fill_grid` is then refused while it remains.

## Placed blocks you open

A block whose file has `opens` ([blocks.md](blocks.md#harvest-drops-fuel-and-what-it-opens)) becomes a `block_entity` row when it is placed, by a player or an operator's `/setblock` (`spacetimedb/src/machines/placed.rs`). Storage (`{ "storage": 27 }`, a chest) gets one container of that many slots; a machine (a furnace) gets an input, a fuel and an output container, sized from its definition (`inputs`, `power.fuel`, `outputs`), and an idle `machine` row; a workbench gets no container. These containers are ordinary `container` rows owned by the database itself, of kind `Backpack`, 64 to a full stack; each has a `block_container` row naming its entity and its role (`Storage`, `Input`, `Fuel` or `Output`).

When the block goes (broken, replaced by `/setblock`, or falling with what held it), every stack its containers held falls from where it stood, keeping its wear, and its entity, containers, `machine` row and timers go. A new map (`/newworld`) removes a world's placed blocks and what they hold without spilling, as it removes the old sections.

### Who may open them

Anyone may use a placed block's containers while the block is within their reach, measured as for breaking it: from where the server last saw them, 6 blocks from their eyes to the block's center, in the same world. `move_stack`, `quick_move`, `split_stack` and `quick_move_into` accept a player's own containers and those; nothing else changes them, so `drop_item` and the creative reducers stay on a player's own. What a slot takes follows its role: storage and input take anything, fuel only items with `fuel`, and output nothing a player puts in (taking out is fine, and a swap into output is refused). Every size check still goes through `Container::slot_limit`.

- `quick_move(container, slot)` on a placed block's slot sends what fits to the caller's hotbar, then backpack; the rest stays.
- `quick_move_into(container, slot, into)` sends a stack from one usable container into another (Shift-click between a block's slots and the player's): onto its stacks of the same item at the same wear first, then into its empty slots that take it. What does not fit stays; it is refused when nothing fits.
- `split_stack` on a placed block's slot splits into an empty slot of the same container that takes it (never an output), else into the caller's hotbar.

Two players may use one chest or furnace at once: every request is its own transaction, and each sees the other's moves in the public tables.

### Workbenches

`craft_grid(all, bench)` and `fill_grid(recipe, all, bench)` take `bench`, the `block_entity` ID of the workbench the player crafts at (0 in the inventory). Hand recipes always craft; a workbench recipe needs `bench` to be a placed block that opens a workbench and is within the caller's reach, else it is refused ("that recipe needs a workbench"). The player crafts in their own grid either way, and a queued craft finishes even if they walk away.

### The furnace

A machine runs one recipe at a time (`spacetimedb/src/machines/work.rs`), and its public `machine` row always shows what it does: `recipe` (empty while idle), `started_at` and `done_at` of the run, and `burn_started` and `burn_until` of the fuel burning (lit while `burn_until` is in the future). The game draws progress and the flame from these times.

- Whenever a player changes one of its containers, the machine wakes. A run whose inputs no longer take its recipe stops at once, its progress lost. An idle machine finds the recipe its input slots take (`Content::match_machine`) whose outputs fit in its output slots. It may start only with power: its fuel still burns, or it lights the first fuel item in its fuel slots (taking one, burning for that item's `fuel` seconds). The run is then done `seconds` later.
- A one-shot timer (`machine_timer`, calling `run_machine`) fires at the run's end or when the fuel runs out, whichever comes first. A timer whose time is no longer the row's next step does nothing, so an old or repeated timer changes nothing.
- At the run's end, if the inputs still take the recipe and the outputs fit, it takes the inputs (each from the slot holding it) and puts the outputs (onto stacks of the same item first), then starts the next run if it can, on the fuel left. When the outputs no longer fit, it stops and waits for a player to take some.
- When the fuel runs out first, the run goes on with the next fuel item, or stops (progress lost) when there is none.
- Fuel never lights when nothing can be smelted, but once lit it burns down, even if the run stops.

What drives a machine is its definition's `Power` (`spacetimedb/src/machines/power.rs`: the slots it needs, whether a run has power, when that runs out); a new kind (an anvil the player hits, steam) is one more arm there and a definition file, not a new runner.

## Tables and reducers

| Name | What |
| --- | --- |
| `container` with kind `CraftingGrid` | The caller's crafting grid; its stacks are `item_stack` rows like any container's. |
| `my_craft_job` (view) | The caller's jobs: `id`, `owner`, `recipe`, `remaining` (crafts left, counting the one in progress), `position`, `done_at` (`Option<Timestamp>`). The `craft_job` table itself is private. |
| `my_bookmark` (view) | The caller's bookmarks: `id`, `owner`, `kind` (`Item` or `Recipe`), `target` (the item's or recipe's ID), `position`. |
| `craft_grid(all, bench)`, `fill_grid(recipe, all, bench)`, `empty_grid()`, `cancel_craft(job)` | See above. `bench` is the workbench crafted at (its `block_entity` ID), 0 in the inventory; workbench recipes need one within reach. |
| `add_bookmark(kind, target)`, `remove_bookmark(kind, target)` | Pins or unpins an item or recipe. It must exist; at most 64 per player, no duplicates. |
| `split_stack(container, slot)` | Moves half a stack (rounded down) to the first empty slot of the same container, or of the other one the player carries (backpack or hotbar) when that one is full; from a full crafting grid, to the backpack; from a placed block's slots with no empty slot that takes it, to the hotbar. |
| `block_entity` | A placed block you open: `id`, `world_id`, `x`, `y`, `z` (the cell it was placed in), `block` (its variant's ID). |
| `block_container` | `container`, `entity` (its `block_entity`), `role` (`Storage`, `Input`, `Fuel`, `Output`). |
| `machine` | A machine's work: `entity`, `recipe` (empty while idle), `started_at`, `done_at`, `burn_started`, `burn_until`. |
| `quick_move_into(container, slot, into)` | See [Who may open them](#who-may-open-them). |

The game reads recipes and matches the grid through the bridge (`vt_recipe`, `vt_recipe_ingredient`, `vt_recipe_cell`, `vt_match_grid` in `crates/bridge/include/voxeltech_bridge.h`), wrapped by `FVoxelGameplayCore::Recipes` and `MatchGrid`; `UVoxelCraftingSubsystem` sends `CraftGrid`, `FillGrid` and `EmptyGrid`.

`position` is also a SQL function name: quote it in `spacetime sql` (`WHERE "position" = 1`). Over the CLI, a `kind` is written `'{"item":{}}'` or `'{"recipe":{}}'`.
