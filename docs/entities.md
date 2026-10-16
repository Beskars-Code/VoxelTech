# Writing creatures, wearables and items

Creatures (the player, later animals and monsters), what they look like and what they wear are definition files, like blocks. A new creature is its entity file plus at least one wearable that paints it (otherwise it has no voxels to show). A new creature, skin, haircut, shirt or armor piece is a new file; no code names it. Run the commands from the repository root.

## The loop

1. Write or change a file in `definitions/entities/`, `definitions/wearables/` or `definitions/items/`.
2. Check every definition: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate`
3. Look at it: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:player` renders the creature as it starts (its default appearance wearing its starting items) to `Saved/BlockPreviews/`. Preview a wearable or item ID to see that starting look wearing it instead.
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
    { "name": "head", "size": [16, 18, 16], "at": [-8, 41, -8], "pivot": [0, 42, 0], "animation": "look" },
    { "name": "right_leg", "size": [10, 22, 9], "at": [-5, 0, -1], "pivot": [0, 21, 3.5], "animation": { "swing": { "angle": 40, "phase": 0 } } }
  ],
  "stats": [
    { "id": "health", "name": "Health", "max": 100, "icon": "voxeltech:heart", "color": "#E0524A" }
  ]
}
```

| Field | Meaning |
| --- | --- |
| `player` | Optional, `false` by default. Exactly one creature is the player. |
| `body` | The hitbox, in blocks: a box with a square footprint `width` wide and `height` tall, and the eyes at `eye_height` above the feet. It never turns, so it never catches on block corners. |
| `movement` | How it moves. `walk`: `speed` in blocks per second, and `jump_speed`, the upward speed of a jump in blocks per second. How high a jump goes depends on the world's gravity (`physics` in the world file), so the same creature jumps higher on the Moon. Optional `fly_speed` (blocks per second): the creature can fly when allowed (the player in creative or with `/fly`). |
| `appearance` | What the creature itself looks like, always drawn: its `slots` in paint order, and the wearable each one starts with. |
| `equipment` | What it wears, drawn over its appearance: its `slots` in paint order, and the items it `starting` wears (each in its wearable's slot). |
| `parts` | The boxes of its model (see below). |
| `stats` | Optional: values the server keeps for each creature of this type, shown as bars (see below). Only the player has them so far. |

Slots paint in order, appearance first, then equipment: a later slot paints over an earlier one. Slot and part names use lowercase letters, digits and underscores.

### Parts

Positions are in voxels (1/31 of a block, the same voxels as blocks) from the point between the feet: `x` toward the creature's front, `y` up, `z` toward its right.

| Field | Meaning |
| --- | --- |
| `size` | Voxels along x, y and z, each from 1 to 255. |
| `at` | The part's corner with the lowest x, y and z. Every part stays within 1024 voxels of the feet (`at` and `at` plus `size`, on each axis). |
| `pivot` | The joint it turns around (halves allowed). |
| `animation` | Optional. `"look"`: tilts up and down with where the creature looks (a head). `{ "swing": { "angle": 40, "phase": 0 } }`: swings forward and back while walking, up to `angle` degrees (0 to 180); `phase` (0 to 1) is where in the stride it starts, and limbs that move opposite each other differ by 0.5. |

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

- `parts` maps a part name to its steps: the same steps as block models (`box`, `noise`, `coat`, `spots`, `relief`, `pattern`, see [blocks.md](blocks.md#steps)). Coordinates are in the part's own box, from 0 to its `size` minus 1, and faces are the part's sides: `east` is its front, `west` its back, `south` its right, `north` its left. Limits written for the 31-voxel block cube follow the part's size instead (a `coat` is at most as deep as the part along that face).
- Each wearable names only its own colors, so two wearables can both call a color `base`.
- A wearable for an appearance slot is a look (skins, faces, hair). A wearable for an equipment slot is shown by an item.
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
| `stack` | Optional, 1 by default: how many fit in one slot, up to 999. |
| `wear` | Optional: the wearable it shows when worn. It goes in that wearable's equipment slot and always stacks to 1. Its icon is drawn from that wearable's voxels, seen from the front, a little from above and its left; look at it with `blocktool item-icons voxeltech:jeans` (see [blocks.md](blocks.md#icon)). |

Items sit in container slots on the server: each player has a backpack (27 slots) and an equipment container (one slot per equipment slot, in order). Only the server moves items (`move_stack`, `quick_move`), and an equipment slot only takes an item worn there.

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

Draw them 11 by 11 (9 by 9 inside a dark outline reads well on light and dark panels). Look at one with `blocktool preview voxeltech:heart`: it is drawn scaled up, on a dark and a light background, into `Saved/BlockPreviews/icon_voxeltech_heart.png`. The game draws each icon pixel as one GUI pixel, with nearest filtering, so pixels stay sharp at any icon size.
