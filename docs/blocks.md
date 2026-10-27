# Writing a block type

How to add a block to VoxelTech. Every block type is one JSON file in `definitions/blocks/`. Nothing else changes: the server, the world generator and `blocktool` pick the file up by themselves.

Blocks are grouped into concern folders such as `rocks/`, `ground/`, `plants/`, `wood/`, `lights/` and `ice/`. Their IDs stay the same when files move. The content loader reads these folders recursively.

Preview output is grouped under `Saved/Previews/`: `Blocks`, `Creatures`, `Effects`, `Icons` and `Features`. Animation clips go under `Animations/<entity>/`, and item icon sheets under `ItemIcons/`. Passing `--out <directory>` writes directly to that directory without adding these groups.

## The loop

1. If the new block is the same as an existing one plus a layer (a new kind of wood), add a variant to that block instead. A new ore is a material file ([materials.md](materials.md)), which adds its variant to `voxeltech:ore`. Otherwise, copy the closest existing block into its concern folder under `definitions/blocks/`, such as `definitions/blocks/ground/sand.json`.
2. Give it a new `id` and `name`, then change its colors and steps.
3. Check it, and render a preview (from the repository root):

   ```powershell
   cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate
   cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:sand
   ```

   A block ID previews all its variants. A variant ID (`voxeltech:log/birch`) previews just that one.

4. Open `Saved/Previews/Blocks/voxeltech_sand.png` (a variant's file is `voxeltech_log_birch.png`). It shows three views: from above (top, east and south faces), from below (bottom, west and north faces), and straight at the south face.
5. Adjust and repeat until it looks right.

A broken file stops loading with the file name and the reason, for example `step 2 (noise): unknown color 'drak'`.

## The file

```json
{
  "id": "voxeltech:stone",
  "name": "Stone",
  "model": {
    "colors": {
      "dark": "#717276",
      "base": "#83848a",
      "light": "#97989d"
    },
    "steps": [
      { "box": { "from": [0, 0, 0], "to": [30, 30, 30], "color": "base" } },
      { "noise": { "colors": ["dark", "base", "light"], "scale": 3, "seed": 11 } },
      { "relief": { "depth": 2, "scale": 5, "seed": 7 } }
    ]
  }
}
```

| Field | Meaning |
| --- | --- |
| `id` | `namespace:name`, lowercase letters, digits and underscores. Base game blocks use `voxeltech:`. Must be unique. |
| `name` | The name players see. |
| `opaque` | Optional, `true` by default. Set `false` for see-through blocks such as leaves or glass, so the blocks behind them still draw their faces. It also decides what stops light: see [Light](#light). |
| `connects` | Optional, `false` by default; see-through terrain blocks only. Extends the model's carved relief into touching variants of the same block, including across section borders. Leaves use this to join their canopy while exposed edges and foliage holes remain. The edge band comes from the model's largest declared `relief.depth`, including inherited and variant steps. |
| `hardness` | Optional: seconds to break by hand in survival (plants 0, other blocks 1 by default), or `"unbreakable"` (bedrock). Creative breaks any block at once. A tool changes it: see [Harvest](#harvest-drops-fuel-and-what-it-opens). |
| `harvest` | Optional: the tool it wants, `{ "tool": "pickaxe", "level": 1 }`. See [Harvest](#harvest-drops-fuel-and-what-it-opens). |
| `drops` | Optional: what breaking it gives; one of itself when left out. |
| `fuel` | Optional: seconds its item burns in a furnace. |
| `opens` | Optional: what right click on it opens: `"workbench"`, `{ "storage": 27 }` or `{ "machine": "voxeltech:furnace" }`. |
| `plant` | Optional, `false` by default. Set `true` for plants such as grass, flowers or bamboo: the game draws the block as its own voxel model (many copies at once, swaying in the wind) instead of block faces, and it never hides the blocks behind it. Leave most of the cube empty and let stems touch `y = 0`, since the plant stands on the block below. Biomes place plants with `ground_cover`. |
| `passable` | Plants only. Optional, `true` by default: you walk through the plant. Set `false` for a plant that blocks you, such as cactus. |
| `size` | Plants only for now. Optional, `[1, 1, 1]` by default: how many cells the block takes along x, y and z (1 to 8 each), facing north. Its model is that many blocks big (`[1, 2, 1]` is 31 by 62 by 31 voxels, coordinates up to `[30, 61, 30]`), drawn from the cell it was placed in. See [Blocks taking several cells](#blocks-taking-several-cells). |
| `model.base` | Optional. Start from another block's model (its colors and steps), such as `"voxeltech:stone"` for ores. A block with no `details` of its own also takes the base's details, so ores keep stone's bumps. The base must have no base and no variants of its own. |
| `model.colors` | Named colors as `#rrggbb`. Steps refer to colors by name. A model uses at most 255 colors, counting its base and variant. The name `empty` is reserved: painting with it removes voxels. |
| `model.steps` | Shape steps, run in order on an empty cube. Later steps change what earlier steps made. |
| `variants` | Optional. See [Variants](#variants). |
| `details` | Optional; solid blocks only. Raised details on top of the faces: see [Details](#details). |
| `glow` | Optional; solid blocks only. Colors that shine faintly by themselves, with no light cast around: see [Glow](#glow). |
| `surface` | Optional. How its voxels take light (how rough, how shiny, whether metal, how much each voxel differs), usually a shared preset such as `"voxeltech:rock"`, for all of them and by color: see [Surface](#surface). |
| `blends_with` | Optional list of block IDs. Where this block and one of them meet on the same surface (two tops side by side, or two sides one above the other), their textures mix across the edge in small clumps, so stone fades into dirt instead of meeting in a line. Naming the pair in either file is enough. |
| `random_rotation` | Optional, `false` by default; solid blocks only. Turns the top and bottom faces' texture a random quarter turn per block (picked by the block's position, so it never changes and every player sees the same), so noisy ground never shows the same block twice. Side faces keep their way up, and details never turn. Only for noise-like textures (dirt, sand, grass tops): a pattern that runs across blocks would break at each edge. |
| `light` | Optional. Light the block gives off, such as a torch's: see [Light](#light). |
| `effects` | Optional. Effects the block plays: `ambient` (on and on while near, a torch's fire, leaves falling) and `break` (once where it disappears; the default debris otherwise). See [effects.md](effects.md). |
| `placement` | Optional. Where players may put it: the faces it hangs on (a torch on a top or a wall, never under a block) and how it looks on a wall. See [Placement](#placement). |
| `rotation` | Optional, `"fixed"` by default. `"axis"` turns a solid full block's vertical model axis along the face clicked: top or bottom stays vertical, east or west runs east-west, north or south runs north-south. Its voxels and raised details turn together. Cannot be combined with hanging `placement` or `random_rotation`. |
| `icon` | Optional. How its item's icon moves in the inventory, such as a torch's flickering flame: see [Icon](#icon). |

Unknown fields are errors, so a typo never gets silently ignored.

## Variants

When blocks differ only by a layer, write one block with variants instead of several copies: one `log` with `oak`, `birch` and `spruce`, or one `ore` (based on stone) with `iron`, `copper`, `tin` and `coal`. Each variant is its own item, such as `voxeltech:log/birch`, and recipes name the variant they use (`docs/crafting.md`). The ore's variants come from material files, one per ore ([materials.md](materials.md)): `ore.json` keeps only the stone base and the pickaxe they share.

```json
"variants": {
  "birch": {
    "name": "Birch Log",
    "colors": { "birch_bark": "#e2ded2", "birch_mark": "#2e2b27" },
    "steps": [
      { "noise": { "colors": ["birch_bark"], "scale": 2, "seed": 71, "only": ["bark"] } },
      { "spots": { "colors": ["birch_mark"], "amount": 0.1, "scale": 2, "seed": 72, "only": ["birch_bark"] } }
    ]
  }
}
```

- Each variant runs the shared model's steps first, then its own. Its colors add to the shared ones, and the names must not repeat.
- A variant may also have its own `details` (steps that run after the block's, with colors added to the details colors) and its own `glow` (naming its own or the shared colors). Ores use both: see a material's `ore.variant`, such as `definitions/materials/copper.json`.
- A variant's own `harvest`, `drops`, `fuel` and `opens` each replace its block's.
- Variant names use lowercase letters, digits and underscores. The variant's ID is `block_id/name`, such as `voxeltech:log/birch`.
- The world places and saves variants. A block without `variants` has one variant whose ID is the block ID.
- A useful pattern: the shared model paints regions with neutral marker colors (`bark`, `wood`), and each variant recolors them with `only`. See `definitions/blocks/wood/log.json`.

## The cube

A block is 31 by 31 by 31 voxels. Coordinates go from 0 to 30 on each axis, and 15 is the center voxel. A block with a `size` has a model as many blocks big: a tall torch's goes up to y = 61.

- `x` grows east, `y` grows up, `z` grows south.
- Faces are `top` (y = 30), `bottom` (y = 0), `north` (z = 0), `south` (z = 30), `west` (x = 0) and `east` (x = 30).

## Steps

Each step is an object with one key, the step kind.

### `box`: fill a box with one color

| Field | Meaning |
| --- | --- |
| `from`, `to` | Opposite corners `[x, y, z]`, both included. `from` must not be past `to` on any axis. |
| `color` | A color name. |

Start most blocks with a full box: `"from": [0, 0, 0], "to": [30, 30, 30]`.

### `noise`: recolor with natural variation

Recolors solid voxels with a smooth random mix of colors. Empty voxels stay empty.

| Field | Meaning |
| --- | --- |
| `colors` | Color names to mix. Middle entries show up most often, the first and last entries least. Repeat a name to make it more common. |
| `scale` | Size of the blotches in voxels, at least 1. Around 2 to 3 reads as grain, around 6 as large patches. |
| `seed` | Any whole number. Change it to get a different pattern. |
| `from`, `to` | Optional box to limit the step to. Give both or neither. |
| `only` | Optional color names. When given, only voxels that currently have one of these colors change. |

### `coat`: a layer of uneven depth from one face

Paints solid voxels near a face, such as grass over dirt, moss or snow. The layer is thicker in some places than others.

| Field | Meaning |
| --- | --- |
| `face` | The face the layer grows from. |
| `color` | A color name. |
| `depth` | `[thinnest, thickest]` in voxels. Thickest is 1 to 31. |
| `scale` | Size of the thickness changes in voxels, at least 1. |
| `seed` | Any whole number. |

A coat from `top` also shows on the sides, because the side voxels near the top are within its depth. That gives the grass block its ragged edge.

### `spots`: scattered patches over what is there

Paints patches over solid voxels and leaves everything else as it was. Use it for ore flecks, bark marks, or holes (with the color `empty`).

| Field | Meaning |
| --- | --- |
| `colors` | Color names for the patches, picked across each patch. |
| `amount` | Roughly the share of voxels covered, above 0 and at most 1. At `scale` 1 it is close to exact. Larger scales give bigger, rarer patches. |
| `scale` | Size of the patches in voxels, at least 1. |
| `seed` | Any whole number. |
| `only` | Optional color names. When given, only voxels that currently have one of these colors change. |

### `pattern`: a repeating grid of colors

Repaints solid voxels with a grid that repeats: plaid, checks, stripes or tiles. Rows go up the model; each row runs around it (along x + z), so the pattern wraps its sides.

| Field | Meaning |
| --- | --- |
| `rows` | The grid as lists of color names, from the bottom row up. Every row has the same number of colors. One row gives vertical stripes; one color per row gives horizontal stripes. |
| `size` | Voxels per grid cell, at least 1. |
| `only` | Optional color names. When given, only voxels that currently have one of these colors change. |

For a plaid, cross bands of colors both ways: where a red band crosses a white one, use a pink. See `definitions/wearables/player/flannel_shirt.json`.

### `relief`: carve real bumps into the faces

Removes voxels just under the surface. Only for see-through blocks (leaves) and plants: a solid block must fill its whole cube, so its bumps go in [Details](#details) instead.

| Field | Meaning |
| --- | --- |
| `depth` | Deepest cut in voxels, 1 to 15. 1 to 3 suits natural blocks. |
| `scale` | Size of the bumps in voxels, at least 1. |
| `seed` | Any whole number. |
| `faces` | Optional list of faces. Leave it out to carve all six. |

## Details

A solid block always fills its whole 31-cube, so it touches its neighbors with no gaps; loading fails if a voxel on its surface is empty. Its bumps, moss, pebbles and grass tufts are raised on top, up to 8 voxels out from each face, in a `details` section shared by every variant (a variant can add its own steps, see [Variants](#variants)):

```json
"details": {
  "colors": { "tuft": "#5c9a37", "tuft_light": "#74b347" },
  "steps": [
    { "bumps": { "height": 2, "scale": 5, "seed": 7 } },
    { "patches": { "colors": ["tuft", "tuft_light"], "height": [2, 6], "amount": 0.3, "scale": 1.5, "seed": 8, "faces": ["top"] } }
  ]
}
```

| Step | Fields | What it does |
| --- | --- | --- |
| `bumps` | `height` (1 to 8), `scale`, `seed`, optional `faces` and `colors` | Soft bumps from 0 to `height` voxels, in the face's own color underneath, or in a mix of `colors`. |
| `patches` | `colors`, `height` `[low, high]` (1 to 8), `amount`, `scale`, `seed`, optional `faces` | Scattered raised patches covering about `amount` of the face, in `colors`. |
| `raise` | `colors`, `height` `[low, high]` (1 to 8), `scale`, `seed`, optional `faces` | Raises every texel whose face voxel has one of `colors` (the model's colors, not the details colors), in that voxel's own color, so spots painted by the model stand out as nuggets exactly where they are. |

The taller step wins on each texel. Details are a height per face texel (no overhangs), drawn by the game on a thin shell above the face, and they cast no shadows yet.

Solid blocks tile: their noise, coats and spots repeat every block side, so a wall of stone reads as one surface. Details form one seamless pattern 4 by 4 blocks wide on each face, laid over the world by position: they run on across blocks of the same kind and repeat only every 4 blocks. The preview shows one block of that pattern standing out of the block.

## Glow

A solid block can make some of its colors shine faintly by themselves, so ore spots show in a dark cave. Unlike [Light](#light), it casts no light on other blocks, so it costs nothing per placed block:

```json
"glow": { "colors": ["iron_dark", "iron", "iron_light"], "strength": 0.12 }
```

| Field | Meaning |
| --- | --- |
| `colors` | Color names from the model (on a variant: its own colors or the shared ones). Voxels of those colors glow, and so do the raised details over them. |
| `strength` | Above 0, at most 1: 1 shines as brightly as a lamp's glowing voxels. Ores use about 0.12, and their dark glints about 0.3. |

The game shows the glow on the block's faces and its raised details alike. It does not light the rock beside it. Previews do not show it; check it in a dark place, for example at midnight with `-VoxelPlaytestTime=00:00`.

## Surface

How a block's voxels take light, as Unreal's materials take it: sand stays dull, ice and wet mud shine, stone is rough voxel by voxel and an ore's metal flecks glint in it. Most blocks name a shared look, a **surface preset** from `definitions/surfaces/`:

```json
"surface": "voxeltech:rock"
```

Some colors can take their own (a preset's ID, or values), so stone stays rock while the ore in it shines:

```json
"surface": {
  "preset": "voxeltech:rock",
  "colors": {
    "gold": "voxeltech:metal_ore",
    "gold_light": { "preset": "voxeltech:metal_ore", "roughness": 0.2 }
  }
}
```

Every value is from 0 to 1:

| Field | Meaning |
| --- | --- |
| `roughness` | 0.9 by default: 0 is a mirror, 1 fully matte. Sand and dirt about 0.95, stone 0.88, polished or wet things 0.2 to 0.5, ice under 0.1. |
| `specular` | 0.35 by default: how much a surface that is not metal reflects; 0.5 is Unreal's usual. Soil and sand about 0.3, wet or crystal 0.5 and more. |
| `metallic` | 0 by default: 1 for bare metal, which reflects in its own color. |
| `variation` | 0 by default: how far each voxel's roughness strays from the others' (up to half of it either way), so a face is not one even sheen. Rock 0.15. |
| `facets` | 0 by default: how far each voxel's face tilts at random (1 is about 30 degrees), so voxels catch the light one by one: rough rock 0.35, glinting metal and crystal 0.7 and more, ice and glass little or none. The tilt fades into a little extra roughness where voxels get smaller than a pixel, so far away it does not flicker. |
| `preset` | In an object: the preset its values start from. Without one, a block's values start from the default and a color's from its block's surface. |
| `colors` | On a block or variant: model colors (on a variant: its own or the shared ones) or details colors, each with a preset's ID or values of its own. Colors with the same value share one surface. |

A **preset** is one file in `definitions/surfaces/` (folders inside only sort them) with an `id` and any of the five values; what it leaves out is the default:

```json
{
  "id": "voxeltech:metal_ore",
  "roughness": 0.28,
  "specular": 0.5,
  "metallic": 1,
  "variation": 0.15,
  "facets": 0.7
}
```

| Group | Presets |
| --- | --- |
| Ground (`ground/`) | `soil`, `sand`, `gravel`, `clay`, `mud`, `wet`, `snow`, `ice`, `packed_ice`, `salt` |
| Rock and ore (`rock/`) | `rock`, `sandstone`, `lustrous` (shiny minerals that are not metal: coal, malachite, salt), `crystal` (quartz, mica, glints), `gem`, `metal_ore` (native metals: gold, silver, copper), `metallic_ore` (metal-looking ores: iron, magnetite, ilmenite), `earthy_ore` (dull ores: bauxite, limonite) |
| Made (`made/`) | `iron`, `glass`, `wood` (planks) |
| Living (`living/`) | `bark`, `moss`, `grass`, `foliage`, `dry_plant`, `waxy_plant` (cactus, bamboo, pumpkin), `petal`, `berry`, `mushroom` |

A variant's `surface` goes on top of its block's: a preset or values replace the block's, and its colors add to them. A block made from another's model (`model.base`) with no `surface` of its own takes the base's, so ores keep stone's rock and only set their flecks apart. The game shows surfaces on faces, raised details (their tops tilt by their facets), leaves, plant models and the far terrain; plant models show only roughness and specular, leaves and the far terrain have no facets, far plants keep the default. Previews and icons do not show surfaces: check them in the game, in sunlight and at a low angle, where shine shows most, and move the camera to see facets glint.

## Light

A block with `light` shines and lights the blocks around it, block by block as Minecraft's light does (`definitions/blocks/lights/torch.json`, `lamp.json`):

```json
"light": { "level": 14, "color": "#ffb565", "glow": ["flame_core", "flame", "flame_edge", "ember"] }
```

| Field | Meaning |
| --- | --- |
| `level` | 1 to 15, as in Minecraft: the light at the block itself, which drops by one for every block it spreads (a level 14 torch reaches 13 blocks out). A torch is 14, the brightest lamp 15. |
| `color` | The light's color, `#rrggbb`. The level scaled by each channel gives the red, green and blue levels (a level 14 `#ffb565` gives 14, 10 and 6), and each spreads on its own, so a warm light turns redder toward its edge. |
| `glow` | Optional color names from the block's shared `model.colors`: voxels of those colors shine (the flame, not the stick). Solid blocks and plants only. |
| `flicker` | Optional, 0 by default: how much the glowing voxels flicker, like a flame, from 0 (steady) to 1 (dips to dark). A torch is 0.18. Only the flame model flickers (and the block's item icon, when its `icon` animation is `flicker`): the light the block gives stays steady. |

The game spreads each placed block's light through the blocks around the camera (`docs/lighting.md`); there is no Unreal point light per block. What stops it comes from the block definitions, never from code naming a block: an opaque block lets no light in, so a lamp shines from its own cell and walls and ground stop it; leaves and other see-through blocks (not opaque, not plants) pass light and lose one extra level; plants and torches pass it freely; water loses two extra levels a block. The same voxels decide the sun's and the moon's shadows: a full opaque cube shades everything behind it, while a partial block (leaves, a plant, a torch) casts the shadow of its shape, traced in cells an eighth of a block wide (a leaf block lets dappled light through; a plant's thin stem casts a thin shadow). A light-giving plant (a torch) does not sway in the wind. `blocktool light-blocks` prints what each variant gives and stops. Previews do not show the glow; see it in the game, for example with `/setblock 67 271 64 torch`.

## Placement

Logs use `"rotation": "axis"`. Right-click a block's side to place a sideways log, or its top or bottom to place a vertical one. No extra key is needed. Logs stay in place when their neighbors go. Fallen logs and tree branches use the same rule during generation; a different block used for a trunk follows its own rotation setting.

Sections save the axis beside the block, so changing another block in a generated section keeps the logs' axes. Packed generated sections without orientation data remain readable and mean upright blocks. `/setblock <x y z> <block> [up|down|north|east|south|west]` accepts the same axes for rotatable blocks; opposite faces on one axis have the same result.

For an existing save, run `worldgen --orient-generated` before starting the updated game, with the follower paused and the capture lock held. It visits every stored generated column, derives the log axes from the published world's seed and definitions, and patches only matching generated cells. It preserves blocks, parts, row IDs and every edited section, then checks each batch against the stored metadata. `--dry-run` counts the candidate cells without writing. This replaces no terrain and can be rerun safely.

By default a player can put a block against any face of a solid block, and it stays when its neighbors go. A block with `placement` hangs on the block it is put against instead, like a torch (`definitions/blocks/lights/torch.json`):

```json
"placement": {
  "hangs_on": ["top", "side"],
  "wall": { "shift": [0, 6, 8], "steps": [ ... ] }
}
```

A tall torch (`definitions/blocks/lights/tall_torch.json`) only stands on tops, and its flame is a block higher than a torch's:

```json
"placement": { "hangs_on": ["top"], "shift": [0, 31, 0] }
```

| Field | Meaning |
| --- | --- |
| `hangs_on` | The faces of a solid block it may be put against: `"top"` (it stands on the block) and `"side"` (it hangs on a wall). Never under a block. Put against any other face, or against a block that is not solid (grass, water), it is not placed and nothing is spent. |
| `stacks` | Optional, `false` by default; blocks that hang only on a `"top"`. It may also stand on a block of its own kind (sugar cane, bamboo, cactus), so cutting a stack breaks everything above the cut. |
| `stands_on` | Optional; blocks that hang on a `"top"`. The blocks it may stand on, by block ID, variant ID or block tag (`["#voxeltech:fertile"]` for grass and flowers, `["#c:sands"]` for cactus); any solid block when left out. Players can only put it there, and biomes only grow it there. |
| `replaceable` | Optional, `false` by default: a block placed in its cell replaces it, like grass and flowers. Without it the block stays (a torch). |
| `shift` | Optional, `[0, 0, 0]` by default: how far the block's ambient effects move when it stands, in voxels (x east, y up, z south), from where they are in a one-block model. A tall torch's flame is 31 voxels above a torch's, so `torch_fire` plays at its tip. It stays within the model. |
| `wall` | Optional; plants only. How it looks on a wall: `steps` run instead of `model.steps`, with the same colors, drawn hanging on a south wall (its back against the cube's `z = 30` side) and facing north. The game turns it for the other walls. A variant's own steps run after them. Without `wall`, a block on a wall shows its own model, turned to face away from the wall. |
| `wall.shift` | Optional, `[0, 0, 0]` by default: how far the block's ambient effects move on a wall, in voxels (x east, y up, z south), so they follow what moved, like a wall torch's flame. |

A placed block that hangs faces away from the block it hangs on: up on a top, north, east, south or west on a side. The world stores that facing beside the block. When the block it hangs on is broken, or `/setblock` replaces it with something that is not solid, it breaks too (and whatever hung on it), and in survival the player who broke the block gets it back (dropped where it stood when their inventory is full). Operators set a facing with `/setblock 67 271 64 torch north` (no hanging rules for cheats). `blocktool preview` draws the wall model beside the block (`<id>_wall.png`). A block is never placed into a cell holding a block that hangs, so holding the button never swaps one torch for another, unless that block is `replaceable`; water still gives way.

Plants that grow on the ground (grass tufts, tall grass, flowers, ferns, mushrooms, bushes, pumpkins, leaf litter, sugar cane, bamboo, cactus) hang on the block below with `"hangs_on": ["top"]`, so breaking that block breaks them too, and a player can only put them on a solid block's top. Their `stands_on` keeps them on fertile soil (the block tag `voxeltech:fertile`: every `c:dirts` block (dirt, coarse dirt, grass blocks, podzol, mud), peat, and jungle, savanna and moonlit grass), and the desert plants on sand too. Lily pads have no `placement`: they sit on water, which never breaks.

### Blocks taking several cells

A block with a `size` above one cell (a tall torch, tall grass, prairie grass and cattails take `[1, 2, 1]`, later a bed `[1, 1, 2]` or a flagpole `[3, 7, 3]`) takes every one of its cells. Biomes grow the tall plants whole ([biomes.md](biomes.md)):

- **Placing.** It goes in the cell the player aims at, like any block, and spreads from there toward its model's far corner, turned with its facing. Every cell must be inside the world, on generated land, and free (air, water or a `replaceable` plant, which gives way: tall grass goes whole), or nothing is placed and nothing is spent. Any block placed into a cell of tall grass removes all of it the same way. A block that hangs checks only the block behind the cell it was placed in.
- **Storing.** Every cell holds the block's palette number and facing. Each section lists in `parts` which part of its block each later cell holds (part 0, the cell it was placed in, has no entry, like a block facing up). Parts count from the placed cell, x fastest, then z, then y, before turning (`Footprint` in `crates/content`).
- **Breaking.** Breaking any of its cells breaks all of them, and in survival gives one item. It hangs by the cell it was placed in: when the block under a tall torch goes, the whole torch goes. `/setblock` on any of its cells removes all of them first.
- **Drawing.** Only the cell it was placed in draws the model and plays the effects. Every cell holds the block, and the lighting reads the palette number alone, so each of its cells gives the block's light. A block taking several cells is never turned at random like grass.
- **Aiming.** Aiming at any of its cells tests the whole model from the cell it was placed in, and the outline covers all of it. The look panel shows `part N` on later cells.

Only plants take several cells for now: solid blocks are drawn as one cube's faces. A bed or flagpole will need a solid big block (collision and faces), and a facing that follows the way the player looks.

One limit: a block that hangs on a block in the next section (across a chunk or level border) does not keep that section from being regenerated, so after `worldgen --rebuild` it can float if the new land has air there.

## Harvest, drops, fuel and what it opens

```json
"harvest": { "tool": "pickaxe", "level": 1 },
"drops": [ { "item": "voxeltech:cobblestone" }, { "item": "voxeltech:flint", "count": [1, 2], "chance": 0.2 } ],
"fuel": 15,
"opens": "workbench"
```

- **`harvest`.** Left out, any tool (or a bare hand) breaks it in its `hardness` and it always drops. `tool` is a tool kind some tool form makes (`pickaxe`, `axe`, `shovel`, `sword`: [materials.md](materials.md#forms-definitionsforms)). With `level` 0 (the default), that kind only breaks it faster. With `level` 1 or more, only that kind at that harvest level or higher makes it drop; anything else breaks it in three times its hardness and it drops nothing. The right tool breaks it in its hardness divided by the tool's `speed`. The server and the game share these rules (`content::break_time`, `content::harvests`; the bridge's `vt_break_seconds`, `vt_harvests`).
- **`drops`.** Left out: one of the variant itself. `[]`: nothing. Each entry is rolled on its own: `item` (an item's ID), `count` (a number, or `[min, max]`; 1 by default) and `chance` (above 0, at most 1; 1 by default). A creature's `life.drops` is written the same way ([creatures.md](creatures.md)).
- **`fuel`.** Seconds the block's item burns in a furnace.
- **`opens`.** What right click on the placed block opens: `"workbench"` (a 3x3 grid that crafts workbench recipes as well as hand ones), `{ "storage": 27 }` (that many slots, 1 to 81) or `{ "machine": "<id>" }` (a machine from `definitions/machines/`).

A block's item stacks to a full stack of the container it is in (64 in a player's backpack and hotbar).

## Icon

Each variant's item shows its model in slots, the hotbar, the item list and recipes, drawn like a Minecraft block: seen from above, the top brightest, the left side darker and the right side darkest. The icon is framed on the model's voxels, so a thin torch or flower fills the slot as a whole block does, and a thin dark outline keeps it readable on any slot. Colors that glow (`light.glow`, and `glow` on solid blocks such as ores) draw at full brightness on every face. Raised details are not drawn.

A block can animate its icon:

```json
"icon": { "animation": "flicker" }
```

| `animation` | Meaning |
| --- | --- |
| `"flicker"` | The light's `glow` colors brighten and dim like the block's flame in the world, by its light's `flicker` (twice as far, as no light flickers around an icon). Needs a `light` with `glow` colors and a `flicker` above 0 (`definitions/blocks/lights/torch.json`). |

An animated icon loops through the UI theme's frames (12, shown 10 a second) in every slot and list at once. Look at icons with (from the repository root):

```powershell
cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- item-icons voxeltech:torch voxeltech:stone
```

It writes `Saved/Previews/ItemIcons/item_icons.png` (each icon as a 1080p slot shows it, enlarged, on a dark slot and a light background, one row per item) and, for an animated icon, the strip of its frames (`item_icon_voxeltech_torch_frames.png`).

## Aiming

Players aim at a plant (a block drawn as its own model: grass, flowers, a torch) only where it has voxels (all of them, for a block taking several cells): aiming beside a torch's stick, or between a tuft's blades, reaches the block behind, to break it or place against it. A wall torch is aimed at as drawn, leaning and turned. Every other block, leaves and glass included, is aimed at as its whole cube, the same as what you bump into. The outline around the aimed block fits the plant's voxels.

## Recipes

- **Stone-like:** full box, a `noise` with 4 or 5 grays, `details` with `bumps` of height 2.
- **Ores:** no new block. Write a material file in `definitions/materials/` ([materials.md](materials.md)) whose `ore.variant` has a `spots` step in the ore's colors, a `raise` detail step on those colors (height `[3, 5]`), a `glow` on them (strength about 0.12; a dark ore glows only on a lighter glint, about 0.3), and a `surface` naming a preset for each of them (`voxeltech:metal_ore`, `metallic_ore`, `lustrous`, `crystal`, `gem` or `earthy_ore`), so they glint in the stone's rock.
- **Two materials on top of each other** (grass over dirt): full box of the bottom material, `noise` on it, `coat` from `top` with the top material, then `noise` with `only` set to the top color, so the top layer gets its own shades.
- **Rough natural blocks:** taller `bumps` with a small `scale`, plus `patches` (moss, pebbles, tufts). Machines and smooth surfaces: no `details`.
