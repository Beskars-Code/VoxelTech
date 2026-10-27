# Tags

Tags group items or blocks under one name, like modded Minecraft's `c:ores/iron` or `#minecraft:planks`: a recipe takes "any planks" instead of one item, and later machines will sort and accept items by tag. A new tag, or a new member of one, is a JSON file; code never names a tag's members. Run the commands from the repository root.

## How it works

- **Two kinds.** Item tags (`definitions/item_tags/`) group items: recipes and machines use them. Block tags (`definitions/block_tags/`) group placed blocks: the look panel shows them, and later tools and world rules will use them. Every block variant is also an item with the same ID, so a block tag can make its item tag too (`items` below).
- **Files add up.** Every file with the same `id` adds its members to that tag, so a mod adds its own planks to `c:planks` with a file of its own, without editing anyone else's.
- **Tags hold tags.** A value written `#c:ores/iron` puts all of that tag's members in this one: `c:ores` holds every `c:ores/<metal>` tag. A tag holding itself, even through others, is refused.
- **Names.** Shared material tags use the common namespace `c:` (`c:planks`, `c:logs`, `c:ores/iron`, `c:rods/wooden`), the convention NeoForge and Fabric share, so mods line up. Game-only tags use `voxeltech:`. A tag with a `name` is shown to players in plain words; one without is technical and shown only in debug views.
- **Recipes.** A recipe key or ingredient written `#c:planks` takes any item of the tag, and its cells may mix kinds ([crafting.md](crafting.md)). Loading refuses two recipes when any of the tag's items would make the grid filled for one make the other.
- **Placing rules.** A block file's `placement.stands_on` names the blocks a plant grows on, often by tag: grass and flowers take `#voxeltech:fertile`, so a new soil joins that tag and every plant grows on it ([blocks.md](blocks.md)).
- **Seeing them.**
  - **Recipe view (JEI):** a slot taking a tag cycles through its items.
  - **Item search:** `#planks` finds every item of a tag whose ID contains "planks".
  - **Tooltip:** holding Shift over an item adds its details. `voxel.Ui.TooltipInfo friendly` shows the names of its named tags; `debug` (the default while we develop) shows its ID and every tag as `#c:planks`.
  - **Look panel:** it lists the block's tags, as names in `friendly` mode and as `#` IDs in `debug` mode (`voxel.Hud.LookInfo`).

## The file

```json
{
  "id": "c:planks",
  "name": "Planks",
  "items": true,
  "values": ["voxeltech:planks"]
}
```

| Field | Meaning |
| --- | --- |
| `id` | `namespace:path`, lowercase letters, digits and underscores, the path's parts split by `/` (`c:ores/iron`). Files with the same ID add up. |
| `name` | Optional: what players read ("Planks", "Iron Ore"). Leave it out for a technical tag. Files adding to the same tag may each give it, the same. |
| `values` | Members. In an item tag: item IDs (a block variant's item has the variant's ID, `voxeltech:planks/oak`). In a block tag: block IDs (all their variants: `voxeltech:planks`) or variant IDs. Either: another tag of the same kind as `#namespace:path`. |
| `items` | Block tags only, `false` by default: also make the item tag of the same ID, holding these blocks' items (and taking this name when it has none). |

The folders below `item_tags/` and `block_tags/` are only for order and may take any name (`block_tags/c/ores/iron.json`); the `id` inside names the tag. Check the files with `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate` (it counts both kinds), then publish and run `sync_content` (see `AGENTS.md`).

## Growing it

- **A new material** (copper, tin) puts each of its forms' items in the tags its forms name (an ingot joins `c:ingots/copper` and `c:ingots`, [materials.md](materials.md)); a tag file with the same ID gives such a tag its `name`. A new wood adds its items to the shared tags with a file of its own.
- **Machines** take tagged inputs the way recipes do (`content::Ingredient`, in `crates/content/src/recipes/ingredient.rs`).
- **Other kinds** (creatures, biomes, fluids) are a new `TagKind` with its folder in `crates/content/src/tags/` and its members' check, like blocks and items.
