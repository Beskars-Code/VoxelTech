# Writing creatures, wearables and items

Creatures (the player, a pig, later more animals and monsters), what they look like and what they wear are definition files, like blocks. A new creature is its entity file plus at least one wearable that paints it (otherwise it has no voxels to show), and the animation it plays (`definitions/animations/`, see [animations.md](animations.md)), which it can share with similar creatures. A new creature, skin, haircut, shirt or armor piece is a new file; no code names it. Run the commands from the repository root.

## The loop

1. Write or change a file in `definitions/entities/`, `definitions/wearables/` or `definitions/items/`.
2. Check every definition: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate`
3. Look at it: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:player` renders the creature as it starts (its default appearance wearing its starting items) to `Saved/Previews/Creatures/`. Preview a wearable or item ID to see that starting look wearing it instead. Watch it move with `blocktool animate voxeltech:player` ([animations.md](animations.md#the-loop)).
4. Repeat until the picture is right. To see it in the game, publish, run `spacetime call --server local voxeltech sync_content`, and use the playtest check with `-VoxelPlaytestView=front` (see AGENTS.md).

## Creatures: `definitions/entities/`

```json
{
  "id": "voxeltech:player",
  "name": "Player",
  "player": true,
  "body": { "width": 0.6, "height": 1.8, "eye_height": 1.62 },
  "movement": { "walk": { "speed": 4.3, "jump_speed": 9.6 } },
  "appearance": {
    "slots": ["skin", "face", "hair", "underwear"],
    "default": { "skin": "voxeltech:skin_fair", "face": "voxeltech:face_blue_eyes", "hair": "voxeltech:hair_blond", "underwear": "voxeltech:diaper" }
  },
  "equipment": {
    "slots": ["shirt", "pants", "shoes"],
    "starting": ["voxeltech:flannel_shirt", "voxeltech:jeans", "voxeltech:work_boots"]
  },
  "parts": [
    { "name": "body", "size": [10, 23, 16], "at": [-5, 20, -8], "pivot": [0, 21, 0] },
    { "name": "head", "size": [16, 18, 16], "at": [-8, 41, -8], "pivot": [0, 42, 0], "parent": "body" },
    { "name": "right_leg", "size": [10, 22, 9], "at": [-5, 0, -1], "pivot": [0, 21, 3.5], "bend": { "name": "right_shin", "below": 11 } }
  ],
  "animation": "voxeltech:humanoid",
  "stats": [
    { "id": "health", "name": "Health", "max": 100, "icon": "voxeltech:heart", "color": "#E0524A" }
  ]
}
```

| Field | Meaning |
| --- | --- |
| `player` | Optional, `false` by default. Exactly one creature is the player. |
| `body` | The hitbox, in blocks: a box with a square footprint `width` wide and `height` tall, and the eyes at `eye_height` above the feet. It never turns, so it never catches on block corners. |
| `movement` | How it moves. `walk`: `speed` in blocks per second, and `jump_speed`, the upward speed of a jump in blocks per second. How high a jump goes depends on the world's gravity (`physics` in the world file), so the same creature jumps higher on the Moon. Optional `run_speed` (blocks per second): how fast it runs, such as the player sprinting; without it, it runs at `speed`. Optional `fly_speed` (blocks per second): the creature can fly when allowed (the player in creative or with `/fly`; animals through their flying goals). Optional `hops` (`{ "length": 2.2, "rest": 0.9 }`): it moves on the ground in hops of at most `length` blocks, resting `rest` seconds before each (frogs, rabbits; `docs/creatures.md`). An operator's `/speed <1-10>` multiplies a player's `speed`, `run_speed` and flying speed, across, up and down (not `jump_speed` nor falling); speed items will multiply in the same place. |
| `appearance` | What the creature itself looks like, always drawn: its `slots` in paint order, and the wearable each one starts with. |
| `equipment` | What it wears, drawn over its appearance: its `slots` in paint order, and the items it `starting` wears (each in its wearable's slot). |
| `parts` | The boxes of its model (see below). |
| `animation` | Optional: the animation it plays, from `definitions/animations/` ([animations.md](animations.md)). It must move only parts the creature has. Without one, it holds still. |
| `stride` | Optional: blocks walked per stride (a step with each foot) for this creature's legs, replacing its animation's `stride`, so creatures with longer or shorter legs share one animation without their feet slipping. |
| `stats` | Optional: values the server keeps for each creature of this type, shown as bars (see below). Only the player has them so far. |
| `life` | Optional: how it lives in the world by itself: hidden health, temperament (passive, neutral, aggressive), bite, goals (wander, graze, sit, fly around, perch...) and where it appears by itself. Every animal has one; the player has none. The format and how it runs: `docs/creatures.md`. |

Slots paint in order, appearance first, then equipment: a later slot paints over an earlier one. Slot and part names use lowercase letters, digits and underscores.

### Parts

Positions are in voxels (1/31 of a block, the same voxels as blocks) from the point between the feet: `x` toward the creature's front, `y` up, `z` toward its right.

| Field | Meaning |
| --- | --- |
| `size` | Voxels along x, y and z, each from 1 to 255. |
| `at` | The part's corner with the lowest x, y and z. Every part stays within 1024 voxels of the feet (`at` and `at` plus `size`, on each axis). |
| `pivot` | The joint it turns around (halves allowed). |
| `parent` | Optional: a part listed above it that it rides on. It moves with that part, then turns on its own joint: a head on a body bobs with it, an ear on a head turns with it. Without one, it rides on the creature. |
| `bend` | Optional: a joint inside the part, `{ "name": "right_shin", "below": 11 }`. The rows below height `below` (1 to its height minus 1) become a part of their own named `name`, riding on the rest and turning at the cut, at the part's pivot `x` and `z`: a forearm on an arm, a shin on a leg. Wearables still paint the whole part (`right_leg`), so a bent limb keeps every voxel they paint; animations move both pieces. Each piece also reaches across the cut with a pointed end, as deep as half the limb's thinner side (a 4-voxel leg: 1 row; an 8-voxel leg: 3 rows), each row one voxel narrower on every side, made of the other piece's voxels there: at rest nothing changes, and bent, the point fills the outside of the knee or elbow (a small notch can show at its outer corner on a sharp bend). A part 1 or 2 voxels thin (a bird's wing) gets no point. It adds no part, so a bend costs the game one mesh, not five. |

Give each part spare room around the bare body (the player has 1 voxel, and 3 above the head) so hair, hats and thick clothes can add volume that moves with the part. Two parts must not paint the same voxel, or their faces flicker.

### Stats

| Field | Meaning |
| --- | --- |
| `id` | Unique among the creature's stats, in lowercase letters, digits and underscores (`health`). The server's rows name it. |
| `name` | What screens call it. |
| `max` | The most it holds, above 0. A new creature starts full. |
| `icon` | The icon beside its bar (see Icons below). |
| `color` | Its bar's color, as `#rrggbb`. |

The server keeps each player's values in the private `player_stat` table, and each player reads their own through the `my_stat` view (`owner`, `stat`, `value`). A player gets a full row for each stat when they connect, also for a stat added later, and a value above a lowered `max` comes down to it; a removed stat's row is ignored. No reducer lets a client change one.

## Wearables: `definitions/wearables/`

A wearable paints one slot of one creature: a skin, a face, a haircut, a shirt, an armor piece.

```json
{
  "id": "voxeltech:jeans",
  "name": "Jeans",
  "entity": "voxeltech:player",
  "slot": "pants",
  "colors": { "denim": "#3e5c8f", "dark": "#2f4a77", "light": "#5a78a8" },
  "parts": {
    "right_leg": [
      { "box": { "from": [1, 5, 1], "to": [8, 20, 7], "color": "denim" } },
      { "noise": { "colors": ["dark", "denim", "denim", "light"], "scale": 1.5, "seed": 71, "only": ["denim"] } }
    ]
  }
}
```

- `parts` maps a part name to its steps (a bent part is painted whole, by its own name: `right_leg`, never `right_shin`): the same steps as block models (`box`, `noise`, `coat`, `spots`, `relief`, `pattern`, see [blocks.md](blocks.md#steps)). Coordinates are in the part's own box, from 0 to its `size` minus 1, and faces are the part's sides: `east` is its front, `west` its back, `south` its right, `north` its left. Limits written for the 31-voxel block cube follow the part's size instead (a `coat` is at most as deep as the part along that face).
- Each wearable names only its own colors, so two wearables can both call a color `base`.
- `glow` (optional): colors that shine by themselves, like a block's glow: `"glow": { "colors": ["spot"], "strength": 0.8 }` (strength above 0, at most 1). The game draws them brighter than lit (the creature material's emissive). Previews do not show it; see it in a dark place in the game.
- `vary` (optional): colors whose hue differs from one creature to the next, `"vary": { "colors": ["skin", "skin_dark"], "hue": 180 }`, turning all of them by the same amount, up to `hue` degrees either way (180 reaches every hue). Each creature keeps its own colors (the game numbers it), and glowing colors glow in their turned hue. `blocktool preview` of a look that varies also writes `<name>_colors.png`, eight numbered creatures side by side.
- A wearable for an appearance slot is a look (skins, faces, hair). A wearable for an equipment slot is shown by an item.
- Variants of an animal (a brown cow, a black sheep) are more wearables for the same creature and appearance slot, named `<animal>_<variant>` (`cow_brown`, `sheep_wool_black`). `appearance.default` picks the one previews show; whatever spawns animals picks among all of a slot's wearables. A sheep's fleece is its own slot (`wool`) over its `skin`, so shearing can take it off.
- To change only the shirt, write a new `shirt` wearable and an item that wears it. To replace the whole look, write a `skin` wearable that paints every part, and leave the other appearance slots out of `appearance.default`.

## Items: `definitions/items/`

```json
{
  "id": "voxeltech:jeans",
  "name": "Jeans",
  "wear": "voxeltech:jeans"
}
```

| Field | Meaning |
| --- | --- |
| `stack` | Optional, 1 by default: how many share a slot. 1: one per slot (tools, worn items, full buckets). A number from 2 to 999: up to that many, or the container's full stack when that is smaller (a bucket's 16). `"full"`: a full stack of the container it is in (block items, ingots, food, sticks). |
| `fuel` | Optional: seconds it burns in a furnace. |
| `model` | Optional: a small voxel model drawn as its icon, for an item that is neither a block nor worn (a stick), written like an effect's shape ([effects.md](effects.md#the-file-definitionseffects)): `size` (1 to 15 voxels a side), `colors` and `steps`. Look at it with `blocktool item-icons voxeltech:stick`. Without one (and without `wear`), an item has no icon. |
| `spawns` | Optional: a creature it puts on the ground where it is used, a spawn egg (`"spawns": "voxeltech:pig"`). In creative mode, using it on a block (right click) asks the server's `spawn_creature`, which checks reach, a free cell on solid ground and creative mode, picks one of the creature's variants at random (one wearable for each appearance slot its default fills; a slot left out of the default, such as a dog's collar, stays empty) and a number for its colors, and adds a row to the public `creature` table; the egg is not used up. Every creature but the player has one (loading refuses a creature no item spawns): `definitions/items/<animal>_spawn_egg.json`, an egg in the creature's two colors, listed in the `c:spawn_eggs` item tag (`#c:spawn_eggs` in the item browser shows them all). Operators remove a world's creatures with `/creatures clear`. From then on the creature lives by its file's `life` section (`docs/creatures.md`); the game draws each with its animated body, moving along the route the server gives it (`Creatures/UVoxelCreaturesSubsystem`). |
| `wear` | Optional: the wearable it shows when worn. It goes in that wearable's equipment slot and always stacks to 1. Its icon is drawn from that wearable's voxels, seen from the front, a little from above and its left; look at it with `blocktool item-icons voxeltech:jeans` (see [blocks.md](blocks.md#icon)). |

Items sit in container slots on the server: each player has a backpack (27 slots) and an equipment container (one slot per equipment slot, in order). Only the server moves items (`move_stack`, `quick_move`), and an equipment slot only takes an item worn there.

How many share a slot depends on the item and the container: each `container` row has a `stack_limit` (its full stack, 64 for a player's), and one rule, `content::slot_limit(stacking, stack_limit)`, gives one per slot, the item's number (at most the full stack) or the full stack. Every stack size check on the server goes through `Container::slot_limit`, and the game asks the same rule through `vt_slot_limit`. Items made from materials (ingots, gems, tools) are items like any other ([materials.md](materials.md)); a tool's item has its `tool` stats and stacks to 1.

Each stack also has a `wear`: how many uses of a tool's durability are spent, 0 for anything else. Wear stays with the items through every move, swap, split, quick move, return from the crafting grid, drop and pickup, and two stacks of one item join only at the same wear.

### Tools, breaking and drops: the server decides

The game only asks; the server decides from the definitions with the tool in the hotbar slot the request names (`break_block(x, y, z, hotbar_slot)`, `attack_creature(creature, hotbar_slot)`). An empty slot or an item without `tool` is a bare hand.

- **Break time.** The game calls `start_breaking(x, y, z)` when a player starts on a block; the server records it (reach checked, private `breaking` table). In survival, `break_block` works out the time with the held tool (`content::break_time`, as the game's `vt_break_seconds` does) and refuses an unbreakable block, and, for a block that takes time, a break that comes sooner than 80% of that time less 0.15 s after the recorded start on that block (`BREAK_SHARE`, `LATENCY_SLACK` in `spacetimedb/src/world/breaking.rs`). The record goes once the block breaks.
- **Drops.** When the held tool harvests the block (`content::harvests`), each entry of its `drops` is rolled on its own and falls on the ground from the block's center; nothing goes straight to the inventory. Blocks that fall because what held them broke (a torch, grass on dug soil) drop theirs too, whatever the tool. A placed chest or furnace also spills everything it held. In creative, blocks drop nothing.
- **Wear.** In survival, each block broken and each hit that lands on a creature adds 1 wear to the tool used; at its `durability` the tool breaks (its stack goes). Tools never wear in creative.
- **Hits.** A hit takes the tool's `damage`, or a bare hand's 5, whichever is more.
- **Creatures.** A creature that dies drops its `life.drops` ([creatures.md](creatures.md)), each entry rolled, where it lies as it goes.

### Items lying in the world

An item can also lie on the ground, as a row of the public `world_item` table (`spacetimedb/src/world_items/`): its world, where it rests (blocks), the item, the count, its wear, when it was dropped, and who threw it. Every source puts one there with the same call, `world_items::spawn(ctx, world, at, item, count, wear, thrower)`, which lets it fall straight down onto the first solid block below `at` (or leaves it at `at` where that land is not stored), and joins it to the nearest pile of the same item at the same wear lying within 3 blocks, so tapping Q, or breaking a row of blocks, makes one pile. One pile holds up to 4,294,967,295 items (its count's largest number); past that, the rest starts a second pile where it lands, so no item is lost. Otherwise only where none lies near does a new one appear. The sources: a player dropping from a slot (Q in the game, the `drop_item` reducer): one item or the whole stack lands about a block and a half in front of the eyes, from the location the server saved for the player, stopping short of a wall; it is refused while the world is getting a new map. A broken block's drops and a dead creature's (`world_items::spawn_loot`, which rolls each entry), and what a removed chest or furnace held (keeping its wear), each fall from where they were.

Each time a player's game reports where they are, they pick up the items within 1.5 blocks of their feet, hotbar first, then backpack; what does not fit stays on the ground, fewer. The thrower waits 2 seconds before picking their own item back up; everyone else may at once. A timer removes items after 5 minutes, and a new map (`/newworld`) removes all of its world's items at once. The game draws the 64 nearest items within 48 blocks, each as its icon pushed out one pixel deep, slowly turning and bobbing, two or three copies for a stack (`WorldItems/UVoxelWorldItemsSubsystem`).

## Icons: `definitions/icons/`

Small pixel-art pictures for the screens: a heart beside health, a sun for clear weather. Stats and weather types name the icon they show, and a world names the icons beside its clock, temperature, humidity and wind (`sky.clock_icon` in `docs/sky.md`, `weather.temperature_icon`, `humidity_icon` and `wind_icon` in `docs/weather.md`); code never names one.

```json
{
  "id": "voxeltech:heart",
  "pixels": [
    "..KK...KK..",
    ".KRRK.KRRK.",
    "KRLLRKRRRRK"
  ],
  "palette": { "K": "#5C1518", "L": "#F7A8A0", "R": "#E0524A" }
}
```

| Field | Meaning |
| --- | --- |
| `pixels` | Rows from the top, 1 to 16 of them, each with the same 1 to 16 characters. `.` is a transparent pixel; any other character is a palette color. |
| `palette` | Each character of `pixels` and its color as `#rrggbb`. Every one is used. |

Draw them 11 by 11 (9 by 9 inside a dark outline reads well on light and dark panels). Look at one with `blocktool preview voxeltech:heart`: it is drawn scaled up, on a dark and a light background, into `Saved/Previews/Icons/icon_voxeltech_heart.png`. The game draws each icon pixel as one GUI pixel, with nearest filtering, so pixels stay sharp at any icon size.
