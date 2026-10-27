# Materials, forms and machines

A material is a substance such as copper or coal. Like GregTech, one material file makes everything of that substance: its ore block, its ingot or gem, its tools, the tags they join, their recipes and the furnace recipe that smelts its ore. A form is one shape every material can take (an ingot, a gem, a pickaxe). A machine is a placed block that works by itself, such as a furnace, and its recipes are recipe files naming it. Run the commands from the repository root.

The content crate builds all of it when the definitions load (`crates/content/src/materials/`, `machines/`, `recipes/machine_recipe.rs`). What a material makes looks to every reader (the server, the game, the tags, the recipe browser, `blocktool item-icons`) exactly like an item, tag or recipe written in its own file. A generated ID that another file already uses stops loading with both sources named.

## The loop

1. A new metal or mineral: one file in `definitions/materials/`. A new shape every material can take (a plate, a dust, a hammer): one file in `definitions/forms/`, then list it in the materials that take it.
2. Check the files, and look at the new items' icons:

   ```powershell
   cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- validate
   cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- item-icons voxeltech:copper_ingot voxeltech:coal
   ```

   `validate` counts materials, forms, machines and machine recipes.
3. A material with an ore changes an ore variant's look only if its `ore.variant` changed. Before and after such a change, compare `blocktool atlas-hashes` (AGENTS.md): every existing line must stay the same.
4. Publish and run `sync_content` (see `AGENTS.md`).

## Materials: `definitions/materials/`

```json
{
  "id": "voxeltech:copper",
  "name": "Copper",
  "colors": { "dark": "#a65a2c", "base": "#d07a3e", "light": "#eb9d5c" },
  "forms": ["ingot", "pickaxe", "axe", "shovel", "sword"],
  "ore": { "harvest": 1, "smelts_into": "voxeltech:copper_ingot", "variant": { "name": "Copper Ore", "...": "..." } },
  "tool": { "harvest": 1, "speed": 4.0, "durability": 180, "damage": 4.0, "head": "#c:ingots/copper", "station": "workbench" },
  "fuel": 80
}
```

| Field | Meaning |
| --- | --- |
| `id` | `namespace:key`. The key (`copper`) names everything the material makes. |
| `name` | What players read, such as `Copper`. Forms put it in their items' names. |
| `colors` | `dark`, `base` and `light` as `#rrggbb`. Forms' models paint with these three names. An ore's material takes the three first colors of its ore variant. |
| `forms` | Optional: the forms it takes, by file name (`ingot` is the form `voxeltech:ingot`, in the material's namespace). Each makes one item. |
| `ore` | Optional: its ore, a variant of `voxeltech:ore` (below). |
| `tool` | Needed when a tool form is listed, and only then: what its tools do (below). |
| `fuel` | Optional: seconds each of its items that is not a tool burns in a furnace (coal's gem). |

### `ore`

| Field | Meaning |
| --- | --- |
| `harvest` | The pickaxe harvest level the ore needs to drop: 1 for coal, copper, tin, malachite, salt, rock salt and galena; 3 for diamond, platinum, ilmenite and rutile; 2 for the rest. The tool kind comes from the ore block's own `harvest` (`definitions/blocks/rocks/ore.json`: a pickaxe). |
| `smelts_into` | Optional: the item one ore smelts into in a furnace. It makes the furnace recipe `<namespace>:smelt_<key>_ore` (10 seconds, one ore for one item). |
| `variant` | The ore variant's layer, written exactly like a block file's variant ([blocks.md](blocks.md#variants)): `name`, `colors`, `steps`, `details`, `glow`, `surface`. It may not set `harvest` (use `ore.harvest`). |

The variant's ID is `voxeltech:ore/<key>`, the same as when `ore.json` listed every ore itself, so stored land, veins (`definitions/veins/`), tags and inventories still read it. The ore block file keeps only what all ores share: the stone base model and the pickaxe. An ore drops itself (no `drops`), so a furnace smelts the ore block's item.

### `tool`

| Field | Meaning |
| --- | --- |
| `harvest` | The highest harvest level its tools reach. |
| `speed` | How many times faster than a hand its tools break blocks of their kind, above 0. |
| `durability` | How many uses its tools last, at least 1. |
| `damage` | Health one hit takes; each tool form adds its own. |
| `head` | The item, or `#` and an item tag, that fills `{head}` in tool forms' recipes (`#c:ingots/copper`). |
| `station` | Where its tools are crafted: `hand` or `workbench` ([crafting.md](crafting.md)). |

## Forms: `definitions/forms/`

```json
{
  "id": "voxeltech:ingot",
  "name": "{material} Ingot",
  "item": "voxeltech:{material}_ingot",
  "tags": ["c:ingots/{material}", "c:ingots"],
  "stack": "full",
  "model": { "size": [12, 4, 6], "steps": ["..."] }
}
```

`{material}` stands for the material: its key in IDs and tags (`voxeltech:copper_ingot`, `c:ingots/copper`), its name in names (`Copper Ingot`).

| Field | Meaning |
| --- | --- |
| `id` | `namespace:name`; materials list it by its name. |
| `name` | The item's name, holding `{material}`. |
| `item` | The item's ID, holding `{material}`. |
| `tags` | Optional: item tags the item joins. A tag file with the same ID may add a `name` and more members ([tags.md](tags.md)). |
| `stack` | Optional, 1 by default: how many share a slot, as an item file's `stack` ([entities.md](entities.md#items-definitionsitems)). A tool stacks to 1. |
| `model` | The item's icon, written like an item file's `model` (`size`, `colors`, `steps`). The material's colors are added as `dark`, `base` and `light`; the form's own colors (a wooden handle) may not use those names. |
| `tool` | Tool forms only: `{ "kind": "pickaxe", "damage": 1.0 }`. The kind is what blocks name in their `harvest`. |
| `recipe` | Tool forms only: a shaped recipe, `pattern` and `key` as a recipe file writes them, and optional `seconds` (1 by default). `{head}` in `key` stands for the material's `tool.head`, `{material}` for its key. |

A tool form's item gets the tool `{ kind, harvest, speed, durability, damage }`: its kind from the form, the rest from the material, the damage being the material's plus the form's. Its recipe's ID is the item's ID, crafted at the material's `tool.station`, making one.

The forms so far: `ingot` (copper, tin, iron, gold, silver, lead, bronze), `gem` (coal, charcoal and flint: the item `voxeltech:coal`, tags `c:gems/coal` and `c:gems`), and the tool forms `pickaxe`, `axe`, `shovel` and `sword`. A tool's damage is its material's plus its form's: the pickaxe adds 1, the shovel 0.5, the axe 3 and the sword 4. A held tool never hits softer than a bare hand (5), so a flint shovel hits like a fist and an iron sword for 10.

## The materials so far

Harvest levels: 0 is a bare hand, 1 flint, stone and copper tools, 2 bronze and iron, 3 waits for steel. A tool breaks a block of its kind in the block's `hardness` divided by its speed; an ore needs a tool at its level or higher to drop, and a block that needs a tool takes 3 times its hardness without one ([blocks.md](blocks.md#harvest-drops-fuel-and-what-it-opens)).

| Material | Ore (level) | Smelts into | Items | Tools (level, speed, uses, damage, where made) |
| --- | --- | --- | --- | --- |
| Flint | none (1 in 4 gravel blocks drop it) | | flint | 1, 2.5, 60, 4, hand |
| Stone | none (head: cobblestone) | | | 1, 3, 120, 4.5, workbench |
| Copper | copper (1), malachite (1) | copper ingot | copper ingot | 1, 4, 180, 5, workbench |
| Bronze | none (3 copper ingots and 1 tin ingot make 4) | | bronze ingot | 2, 5, 300, 5.5, workbench |
| Iron | iron (2), magnetite (2), limonite (2) | iron ingot | iron ingot | 2, 6, 400, 6, workbench |
| Coal | coal (1) | coal | coal (fuel 80) | |
| Charcoal | none (a furnace burns logs into it) | | charcoal (fuel 80) | |
| Tin | tin (1) | tin ingot | tin ingot | |
| Lead | galena (1) | lead ingot | lead ingot | |
| Gold | gold (2) | gold ingot | gold ingot | |
| Silver | silver (2) | silver ingot | silver ingot | |
| Diamond, platinum, ilmenite, rutile | one each (3) | | | |
| Salt, rock salt | one each (1) | | | |
| Bauxite, cobaltite, garnierite, graphite, lepidolite, pentlandite, pyrite, sphalerite, spodumene | one each (2) | | | |

The tool forms' items are `voxeltech:<material>_pickaxe`, `_axe`, `_shovel` and `_sword`. A material with no smelting result and no items only gives its ore block for now (the rest wait for the machines that use them).

## Machines: `definitions/machines/`

```json
{ "id": "voxeltech:furnace", "name": "Furnace", "inputs": 1, "outputs": 1, "power": { "fuel": 1 } }
```

| Field | Meaning |
| --- | --- |
| `inputs`, `outputs` | How many input and output slots it has, 1 to 9. |
| `power` | What drives it. `{ "fuel": N }`: it burns items with `fuel` (a material's, an item file's or a block's) from N fuel slots. A machine the player hits (an anvil), steam or electricity will each be a new kind here. |

A block opens a machine with `"opens": { "machine": "voxeltech:furnace" }` ([blocks.md](blocks.md#harvest-drops-fuel-and-what-it-opens)). The server keeps each placed one as a `block_entity` row with its containers (`spacetimedb/src/machines/`).

## Machine recipes: `definitions/recipes/`

A recipe file with `machine` instead of `station` and a shape:

```json
{
  "id": "voxeltech:smelt_copper_ore",
  "machine": "voxeltech:furnace",
  "inputs": [{ "item": "voxeltech:ore/copper", "count": 1 }],
  "outputs": [{ "item": "voxeltech:copper_ingot", "count": 1 }],
  "seconds": 10
}
```

| Field | Meaning |
| --- | --- |
| `machine` | The machine that runs it. |
| `inputs` | What one run takes, each in its own input slot: an item, or `#` and an item tag for any of its items, and how many. At most the machine's input slots; each item or tag once. |
| `outputs` | What one run makes, each in its own output slot. At most the machine's output slots. |
| `seconds` | How long one run takes, above 0 and at most 600. |

Grid recipes and machine recipes share one set of IDs but never mix: the crafting grid matches only grid recipes (`Content::match_grid`), and a machine only its own (`Content::match_machine`, given its occupied input slots as item and count: each input in its own slot with at least its count, and nothing else). A machine runs the first of its recipes in ID order that takes its inputs; loading refuses a recipe whose inputs an earlier recipe of the same machine would take.

Smelting makes these from the materials: copper and malachite ores into copper ingots; tin into tin ingots; iron, magnetite and limonite into iron ingots; gold, silver and galena into gold, silver and lead ingots; coal ore into coal.
