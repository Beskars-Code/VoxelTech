# Fluids

How fluids (water, lava) work and how to add one. A fluid is one file in `definitions/fluids/`: how it flows, and how its block looks. What happens where two fluids meet is a file in `definitions/fluid_reactions/`. Buckets are items that name the fluid they hold. Run the commands from the repository root.

## How it works

- **A fluid is a block with states.** Each fluid file makes a world block of the same ID, with one variant per state a cell can be in: the source (`voxeltech:water`, the block itself, so generated seas keep their palette number), flowing amounts 1 to 7 (`voxeltech:water/level_3`), and falling (`voxeltech:water/falling`, fed from above). The state is the variant, so sections store fluids like any block and nothing new is saved per cell. Only the source is an item; flowing and falling cells are not.
- **Only the server flows them.** A change beside a fluid (breaking or placing a block, a bucket, `/setblock`) wakes the fluid cells there (`spacetimedb/src/world/fluids/queue.rs`, the private `fluid_wake` table). A timer runs every tenth of a second while any wait, steps up to 256 cells that are due, writes their changes and wakes the fluid cells around those, each due after its fluid's `step_ms`. Once nothing changes nothing waits, and the timer stops. Fluid generated with the land stays still until something changes beside it.
- **The rules are Minecraft's** (`crates/fluids`, pure, with no SpacetimeDB, so a separate program could run it later). A cell falls first. When it cannot, it spreads sideways, each cell `drop` less than the one feeding it (water `drop` 1 spreads 7 cells over flat ground, lava `drop` 2 spreads 3). A source over a hole only falls, unless three sources surround it. A flowing cell no longer fed dries up. A fluid that `renews` (water) makes a new source between two sources over ground or more of it. Fluid washes away lone plants that give way (grass, flowers); anything else stops it, and so does land not generated yet. It does not seek out the nearest drop yet, so it spreads evenly in every direction.
- **Reactions are data.** Where a cell of a reaction's `fluid` touches its `touching` fluid beside it or above it, the cell turns into a block: `source_becomes` for a source, `flowing_becomes` otherwise (lava meeting water turns to basalt or stone). Fluid flowing into a fluid it reacts with turns that cell into `flowing_becomes`.
- **Flowing marks sections edited.** Every section a fluid changes is stored `edited`, like a player's change, so world generation never puts the old fluid back. The game receives edited sections from the server and redraws them.
- **Drawn at its height.** The mesher (`crates/mesher/src/fluid.rs`) draws a cell's top at its state's height (full for a source or a falling cell, `amount / 8` for flowing), with each corner at the average of the cells around it, so flowing fluid slopes down from its source. A see-through fluid (`"see_through": true`, water) is drawn with the water material; any other (lava) as terrain faces from its block's tiles. `appearance` scrolls those tiles and sets how bright their glowing colors are. A glowing fluid lights only from its open surface, with one light per 3 by 3 patch of it (`FVoxelTerrainCore::FindSpots`), so a lake is not a light per block.
- **Surface and impact effects.** A fluid's ambient effects play only from open top surfaces, at the drawn height, so buried lava does not fill caves with particles. Its `interactions.waterfall` plays continuously at the bottom of a falling column at least two falling cells tall, where it hits ground or a pool of the same fluid. Water chooses mist and droplets; lava chooses glowing spray. The existing particle limits and 32-block ambient range apply.
- **Bodies make wakes.** `FVoxelLiquidContact` (`Source/VoxelTech/*/Liquids/`), called by the shared body component after movement, samples the loaded cells around the player or creature's hitbox. It uses the mesher's corner heights and the same triangles. Moving into the surface plays `interactions.contact`; moving through it repeats after the configured distance and time. Standing still, first appearing, teleporting more than three blocks in a frame, or a frame longer than a quarter second plays nothing. A fully submerged body makes no surface wake. Contact effects also stay within 32 blocks of the camera. None of these effects changes fluid cells or sends network messages.
- **Buckets.** An item with `fluid` holds that fluid and stacks to 1; its `empty` item is the container it becomes once poured (`voxeltech:bucket`). Right click with a full bucket pours a source against the face aimed at, where there is air, flowing fluid or a lone plant. With an empty bucket the aim stops at fluid sources too, and right click takes one up into the item `Content::filled_with` names. In survival the bucket swaps between empty and full (dropping at the player's feet when there is no room); in creative it stays as it is. The server checks reach and the hotbar slot (`use_bucket`, `spacetimedb/src/world/fluids/bucket.rs`).
- **Not yet:** swimming, drowning, lava burning or lighting fires, water around plants and fences (waterlogging), tanks and pipes, the surface moving along the simulated flow direction. Contact ripples are expanding voxel rings and droplets; they do not displace the fluid mesh. At a section corner, the current mesher's missing diagonal neighbors can still leave a small surface step.

## The loop

1. Add or change a file in `definitions/fluids/` (and a reaction in `definitions/fluid_reactions/`, a bucket in `definitions/items/`).
2. Check it: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate` (it counts fluids and reactions).
3. See how it flows without the game: `cargo run -q --manifest-path crates/Cargo.toml -p voxeltech-fluids --example flow -- voxeltech:lava` pours one source on flat ground, flows it as the server does until it settles, and prints the ground layer from above (`S` source, `F` falling, `1` to `7` flowing, `#` a block a reaction made). Add `--height 5` to pour it 5 blocks up, `--meets voxeltech:water` to put a source of another fluid 4 blocks east.
4. Look at its block: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:lava` writes one preview per state to `Saved/Previews/Blocks/`. Look at a bucket's icon: `cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- item-icons voxeltech:lava_bucket`.
5. Publish, run `spacetime call --server local voxeltech sync_content` (new states need palette numbers), rebuild the game, and pour it from a bucket in creative mode (the inventory lists every item).
6. Watch the server step it: `spacetime sql --server local voxeltech "SELECT COUNT(*) AS waiting FROM fluid_wake"` as the server owner (the table is private) shows how many cells wait; it falls to 0 once the fluid settles.

## The file (`definitions/fluids/`)

```json
{
  "id": "voxeltech:lava",
  "name": "Lava",
  "flow": { "drop": 2, "step_ms": 1500 },
  "light": { "level": 12, "color": "#ff7a2e", "glow": ["crust", "hot", "bright", "core"], "flicker": 0.04 },
  "model": { "colors": { "...": "..." }, "steps": [ "..." ] }
}
```

| Field | Meaning |
|---|---|
| `id`, `name` | The fluid's ID, also its block's, and its name. |
| `flow.drop` | How much a flowing cell holds less than the one feeding it, 1 to 7: it spreads `7 / drop` cells over flat ground. |
| `flow.step_ms` | How long it waits before each step, 100 to 60000 milliseconds: water 250, lava 1500. |
| `flow.renews` | Optional, `false` by default. Whether a cell between two sources, over ground or more of it, becomes a source too. |
| `see_through` | Optional, `false` by default. `true` draws it with the water material; otherwise it is drawn as terrain faces from its model. |
| `model` | Its block's model, written like a block's (`docs/blocks.md`). Every state shares it. |
| `light` | Optional. Light it gives off, written like a block's. Only a fluid that is not see-through may name `glow` colors. |
| `effects` | Optional. Effects its block plays, written like a block's (`docs/effects.md`). A fluid plays no `break` effect unless it names one. |

## Appearance and interactions

Both objects are optional. For example, an opaque molten fluid can set:

```json
"appearance": { "scroll": [0.024, -0.016], "glow": 0.24, "pulse": 0.18, "molten": true },
"effects": { "ambient": ["voxeltech:lava_surface"] },
"interactions": {
  "contact": "voxeltech:lava_contact",
  "waterfall": "voxeltech:lava_fall",
  "spacing": 0.8,
  "interval": 0.4
}
```

- `appearance.scroll`: two tile widths per second, each from -1 to 1 (default `[0, 0]`). The near and far opaque terrain materials wrap within the fluid's own tile, retaining the original texture gradients for stable mip selection. Values are stored in a compact data texture, in steps of about 0.008. This is visual drift, independent of server flow speed and direction.
- `appearance.glow`: 0 to 2 (default 1), multiplying the material brightness of `light.glow` colors. It does not change the light the fluid gives to surrounding blocks. Leave cooled crust out of `light.glow` to keep it dark. The see-through water material does not use these opaque-surface settings.
- `appearance.pulse`: 0 to 1 (default 0), how much those glowing colors slowly dim and brighten. The phase varies across the world.
- `appearance.molten`: boolean (default false). The shared opaque near/far shader adds broad moving crust islands and connected hot channels in world coordinates. Crust darkens both the surface color and its emission, so surrounding lava light does not turn the whole lake into a bright orange floor. The atlas remains the small-scale voxel detail.
- `interactions.contact`: an effect ID using only `burst` emitters. Its position is the center of the contact surface. Put a ring at `from: [15, 1, 15]`, `to: [15, 1, 15]`; its model stays horizontal when it has no spin. Growing `size` and a fading opacity make a ripple.
- `interactions.waterfall`: an effect ID using only `per_second` emitters. Positions are relative to the landing point: the falling cell's bottom when it reaches ground or a pool below, or the top edge of an open pool beside its lowest cell. A pool covered by the falling cell is full at that corner, including a flowing state. Enclosed shafts emit no mist. Use y close to 0 for the impact, then velocity, gravity and wind to lift the mist.
- `interactions.spacing`: blocks traveled between wakes (default 0.6, range 0.1 to 8).
- `interactions.interval`: minimum seconds between contact effects from one body (default 0.22, range 0.05 to 5), including repeated surface entries.

Loading rejects missing effect IDs and the wrong emission mode. A new fluid can choose existing effects or add its own files without changing client code. Ambient effects and impact effects use the existing column source pipeline; contact effects use `UVoxelEffectsSubsystem::FluidContact`. Their fractional positions pass through the bridge unchanged.

Liquid sources carry a local influence from 0 to 1. `FVoxelLiquidInfluence` estimates bulk from contiguous same-family fluid along four horizontal probes (up to four blocks each) and a downward probe (up to eight blocks), weighted by each state's fill amount. A wall, another fluid or an unloaded cell ends a probe. This is a bounded bulk estimate, not an exhaustive volume count or a change to fluid pressure on the server.

Waterfall influence also uses the falling stream's cross-section and up to 64 consecutive falling cells above the landing. It samples the falling layer above the impact, so a large receiving pool does not count as a wide falling stream. The response saturates: a bucket stays gentle, wide/deep lakes become more active, and wide/tall falls throw more and larger spray. Each emitter chooses its response gains in [effects.md](effects.md). Contact rings and droplets receive the same bulk influence.

Changed, arriving and retired columns invalidate their neighboring source columns, including diagonals. At most two source columns refresh per frame, nearest first, without remeshing terrain or sampling per particle. Refresh keeps each emitter's existing emission debt. The existing 1,024-particles-per-shape limit remains. Water's vertical faces have downward-moving aeration streaks; these use face orientation, so exposed vertical pool edges receive them too. Mist uses rounded voxel puffs, layered heights and depth fading against opaque geometry.

After changing the shared shaders or effect material graph, regenerate the `base`, `water` and `effect_see_through` steps in `Tools/assets/setup_editor_assets.py`, plus the horizon materials in `Tools/assets/setup_horizon_assets.py`. These are Unreal commandlets and must wait whenever Unreal launches are prohibited. Deploy the new appearance encoding, definitions and rebuilt materials together.

## A reaction (`definitions/fluid_reactions/`)

```json
{
  "id": "voxeltech:lava_meets_water",
  "fluid": "voxeltech:lava",
  "touching": "voxeltech:water",
  "source_becomes": "voxeltech:basalt",
  "flowing_becomes": "voxeltech:stone"
}
```

`fluid` and `touching` are two different fluids; `source_becomes` and `flowing_becomes` are block variants that are solid and hang on nothing.

## A bucket (`definitions/items/`)

```json
{
  "id": "voxeltech:lava_bucket",
  "name": "Lava Bucket",
  "fluid": { "id": "voxeltech:lava", "empty": "voxeltech:bucket" },
  "model": { "size": [12, 12, 12], "colors": { "...": "..." }, "steps": [ "..." ] }
}
```

`fluid.id` is the fluid it holds and `fluid.empty` the item it becomes once poured, an item holding no fluid. An item holding a fluid stacks to 1 and is neither worn nor spawns a creature. Any item some full container names as `empty` takes fluids up.
