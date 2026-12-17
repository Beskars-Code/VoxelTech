# Biomes, landforms and features

How the land is dressed and shaped, and how to add to it. A new biome, landform or feature (tree, rock, bush, pool) is a new file in `definitions/`; only a new landform *kind* or feature *shape* needs code. Run the commands from the repository root.

## How it works

- **Terrain first, then landforms.** The world's terrain (`realistic`: continents, mountain chains, gullies, hills) gives every column a height. Ranges a few kilometers apart hold chains of eroded ridges; ground keeps its height up to 60% of `mountain_height`, then eases toward it, so the highest peaks stay pointed instead of flattening into plateaus.
- **Each biome's relief.** On top of that, every land biome shapes its ground with its `relief`: a share of the world's rolling hills, escarpments (level steps up to three high with steep stone faces, in some areas), crags (steep rocky knobs and ridges) and small bumps, so plains roll and step, savannas and badlands climb in benches, moors and taiga break into rock. A column blends the relief of every land biome whose climate is close to its own (from its sea-level climate, cooled by its height), so the ground changes over hundreds of blocks instead of stepping at a border; landform biomes keep their landform's shape. Coasts change kind every few kilometers: bluffs 5 to 18 blocks high rising steeply behind a beach of varying width, low dunes, or plain beaches, and the seabed drops and the land rises quickly at the shore, so beaches are tens of blocks wide instead of hundreds. The relief and coast shapes are in `crates/worldgen/src/generate/relief.rs`. The rolling hills are `hill_height` blocks high and about `hill_spacing` apart, in areas from flat (15% of the height) to fully hilly about 1.8 km wide. They grow in over the first 7 blocks above the sea, flatten out on river banks (coming back over 40 blocks) and at lake shores, and give way where a landform shapes the ground, so dunes stay in the Dune Sea and mesas stay clean. The river map never sees them, so rivers keep their courses. **To try another size, edit `hill_height` and `hill_spacing` next to `mountain_height` in the `terrain` section of `definitions/worlds/terra.json`** and rerun `worldview` (`hill_height` 0 turns them off); the area size, the flattest share and the shore band are consts at the top of `crates/worldgen/src/generate/relief.rs`. `worldview` draws each view from a low camera too (`<view>_perspective.png`), to judge the ground as a player sees it without running the game. Landforms then reshape some regions: terraced mesas, spire fields, canyons, volcanoes, dunes, sea cliffs, fjords, atolls and sinkholes. Each landform stands in blotches of its own noise (`region`), only within its `climate`, inland (fading out toward the coast), on the coast or in shallow seas. Each column works out its climate once for all of them, so more landforms cost little. Where two regional landforms meet (their climates overlap), only the stronger shapes the ground, with the weaker one's strength taken off, so the ground eases from one to the other instead of stacking them; keep their climates apart where you want both whole. Towers, pits, cones and rings then stand on top of whatever won (a mesa included), each as tall as its region holds it at its own center, so it stands whole, and each claims its own columns for its landform's biome: spire towers and sinkhole pits, and the volcanoes and atolls, which stand alone and take no part in the regional pick.
- **Rivers on two levels.** Once per world, a coarse map of the terrain (cells 256 blocks wide, landforms included but not their narrow parts: canyon cuts and sinkhole pits, which a cell would take for basins, and spire or butte towers; nor fjords at all) is drained to the sea: enough flow carries a river, basins at least 14 blocks deep hold lakes, and a river cuts through the rim of a shallower one. Near a river, each chunk works out the river's bends itself from the seed and the pair of cells it runs between. Some stretches dropping at least 14 blocks form waterfalls: the seed chooses a supported ledge on the course, a short sheet of falling water joins the upper stream to the lower one, and the receiving pool widens and deepens. Other stretches retain their gentle slope. Fall profiles belong to the existing coarse drainage map; no simulation or neighboring chunk is needed. Everything else (biomes, landforms, features, caves, ores) is worked out per column or per seeded grid cell, so it costs nothing up front however big the world is. Keep it that way: a new system must never scan the whole world.
- **Climate.** Temperature and humidity drift across the map (colder higher up). A third map, variety, makes biomes with a similar temperature and humidity take turns in patches. Each biome names the climate it fits best (`temperature`, `humidity`, `variety`); a place takes the closest one, with variety counting half as much as the other two.
- **Picking a biome.** Under water (sea, lake, river) is an `ocean` biome, just above the nearest water a `shore` biome, elsewhere a `land` biome. Lava keeps its landform's land biome and never gets a frozen-water surface. Where a landform stands strongly, the biomes that belong to it (`landform`) are picked instead of the others, so Red Rock Canyon covers the canyons and Volcanic Peaks the cones. A biome with `above` appears only on ground that high. Near a border, places take one of the two closest biomes in small clumps, so biomes blend instead of meeting in a line.
- **Dressing the ground.** A biome's `surface` tops the ground, `surface_patches` scatter other blocks over it (stone through grass, snow on gravel; plants grow on a patch only when it says `"plants": true`), and `soil` lies under it. Steep ground is bare rock: the world's stone, or the biome's `strata`, level bands of rock that also replace stone near the surface (mesas, canyon walls). Ores stay in the bands.
- **Plants and features.** `ground_cover` grows plants on top of the ground (grass, flowers, leaf litter, cattails, pumpkins), each column deciding its own, and only on a surface the plant's block file lets it stand on (`placement.stands_on`, [blocks.md](blocks.md#placement)): grass and flowers on fertile soil, never on stone, sand, gravel or snow. `features` place trees, rocks, bushes, fallen logs, spires and pools on grids of square cells, at most one per cell; every layer with the same spacing shares one grid across biomes, so the biome at a cell's spot decides what stands there. Where features of two grids would put blocks in the same cell (leaves on leaves aside), the one on the narrower grid gives way, so a tree makes room for a rock, a giant tree or a pool, and every feature for a vein's rock; put the commoner kinds on the narrower grids. Reuse a spacing already in use where you can: each distinct spacing is one more grid every chunk checks.
- **No tints.** Grass, leaves and water have no per-biome color: a biome looks different by using other blocks (`moonlit_grass`, `leaves/maple_red`, `white_sand`). A new look is a new block variant (`docs/blocks.md`).
- **Content only.** No Rust code names a biome, landform, feature or block; the world lists the biomes and landforms it uses.

### Travel between places

Terra uses a climate `scale` of 3000 blocks so its temperature, humidity and variety change over shorter distances. This makes biome regions smaller without changing the dimensions of trees, rocks or landforms. Volcanoes, atolls, table mountains, monument buttes and karst sinkholes also use closer placement grids, within the clearance their full shapes require. Ordinary decoration density, terrain heights and terrain wavelengths keep their existing settings.

Climate also selects the relief blended at a location and which landforms can stand there. Changing its scale redistributes those terrain styles; it does not preserve the old ground height at each coordinate. Landform `region.size` stays unchanged so regional shapes keep their broad transitions. These changes apply when terrain is generated. Existing stored blocks keep their old geography, and edited sections must remain intact during any later refresh. Compare the old and new definitions with `worldview` before choosing how to update a saved world.

## The loop

1. Add or change files in `definitions/biomes/`, `definitions/landforms/` or `definitions/features/`, and list new biomes and landforms in the world file (`definitions/worlds/terra.json`, `biomes` and `landforms`).
2. Check them: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate`.
3. Look at a feature without the game: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:willow_tree` writes `Saved/Previews/Features/feature_voxeltech_willow_tree.png`, three samples on a plate of ground, one voxel per block in the block's average color.
4. Read the numbers and maps: `cargo run -q --release --manifest-path crates/Cargo.toml -p worldview -- --seed <seed>` prints each biome's share of the whole world and of the views around spawn and the highest peak. Every biome should have a real share and none should take over. `--find "Red Rock Canyon"` prints the biome's nearest spot; add `--at <x>,<z>` for a 1 km close-up of it (its `terrain`, `biomes`, `landscape` and `section` layers show the landform and every tree).
5. Publish, run `spacetime call --server local voxeltech sync_content`, rebuild the stored land with `worldgen --rebuild` (it leaves sections players edited alone), rebuild the game, and look at it from high up: `powershell -File Tools\biome_views.ps1 -Biomes "Red Rock Canyon","Cherry Blossom Grove"` (needs `worldgen --follow` running).

## Biomes (`definitions/biomes/`)

```json
{
  "id": "voxeltech:red_rock_canyon", "name": "Red Rock Canyon", "place": "land",
  "temperature": 0.85, "humidity": 0.15, "variety": 0.5, "landform": "voxeltech:red_rock_canyons",
  "surface": "voxeltech:red_sand",
  "surface_patches": [{ "block": "voxeltech:terracotta/orange", "amount": 0.25, "size": 10 }],
  "soil": "voxeltech:red_sandstone", "soil_depth": [3, 5],
  "strata": { "bands": ["voxeltech:terracotta/red", "voxeltech:terracotta/orange", "voxeltech:red_sandstone"], "band_height": 3, "depth": 70 },
  "features": [{ "spacing": 23, "chance": 0.2, "kinds": ["voxeltech:hoodoo"] }],
  "ground_cover": [{ "plant": ["voxeltech:dead_bush"], "chance": 0.02 }],
  "map_color": "#c0542e", "weather": { "wind": 1.3, "precipitation": 0.1 }
}
```

| Field | Meaning |
| --- | --- |
| `place` | `land` (default), `shore` or `ocean`. |
| `temperature`, `humidity` | The climate it fits best, each from 0 (cold, dry) to 1 (hot, wet). |
| `variety` | Optional, from 0 to 1 (0.5 by default): which of the biomes of a similar climate it is. Put a new biome at 0.15 or 0.85 to share a climate with the ones at 0.5. |
| `landform` | Optional: the landform it belongs to. It then appears only where that landform stands, and wins there over the biomes of its place without one (an atoll's lagoon is an `ocean` biome, its islands a `shore` one). The world must list the landform. |
| `above` | Optional: lowest ground (blocks above sea level) it appears on. |
| `relief` | Optional, land biomes: `hills` (share of the world's rolling hills, 0 to 3, default 1), `cliffs` (height of each escarpment step in blocks, 0 to 40, default 0), `crags` (height of rocky knobs, 0 to 40, default 0), `roughness` (height of small bumps, 0 to 6, default 1). Check the result with `worldview --at` and its `_perspective.png`. |
| `surface`, `soil`, `soil_depth` | Top block, the block under it, and `[thinnest, thickest]` soil with the surface. |
| `surface_patches` | Optional, tried in order: `block`, `amount` from 0 (none) to 1 (nearly everywhere), `size` (rough patch width in blocks), `plants` (`true` lets the biome's ground cover grow on it; bare by default). |
| `strata` | Optional: `bands` from the bottom up (repeating up the world), `band_height` in blocks, and `depth` below the ground they reach. Bare cliffs show them from the top down. |
| `frozen_water` | Ocean biomes only: the block on top of their water (ice). |
| `features` | Layers: `spacing` (grid cell width), `chance` per cell, `kinds` (feature IDs, picked by their `weight`). One layer per spacing. |
| `ground_cover` | Plants tried in order, the first that grows wins: `plant` (variants from the bottom up; a stack taller than the list repeats the second to last, so `["voxeltech:bamboo/stalk", "voxeltech:bamboo/top"]` grows any height), `chance`, `clumps` (0 even to 1 in patches), `height` (`[shortest, tallest]` stack), `on` (`ground` or `water` for shallow inland water), `vein` (only above that ore vein). A plant taking several cells (tall grass, prairie grass, cattail: a block `size` of `[1, 2, 1]`, see [blocks.md](blocks.md#blocks-taking-several-cells)) grows whole: it is the only `plant`, with `height` its own (`[2, 2]`), and the generator stores which part each of its upper cells holds. |
| `map_color` | Its color on worldview's biome map. |
| `weather` | `wind` and `precipitation` factors, and the biome's haze: `fog` (0 to 1, on the weather types' scale, added to the weather's fog) and `fog_color` (`#rrggbb`, tinting the fog by its share of the thickness: sandy over deserts, green over jungles, brown over bogs). The fog eases to a new biome's haze as the player walks in (`voxel.Weather.Fade`, 6 s). See `docs/weather.md`. |

## Landforms (`definitions/landforms/`)

```json
{
  "id": "voxeltech:volcanoes", "name": "Volcanoes",
  "region": { "size": 6000, "amount": 0.4 },
  "climate": { "temperature": [0.7, 1], "humidity": [0.25, 0.75] },
  "map_color": "#4a2a24",
  "shape": { "volcanoes": {
    "spacing": 1400, "radius": [300, 520], "height": [110, 190], "crater": 0.12,
    "lava": { "fluid": "voxeltech:lava", "fill": [0.08, 0.98], "overflow_chance": 0.3, "flow_width": [4, 9] }
  } }
}
```

| Field | Meaning |
| --- | --- |
| `region` | `size`: rough width of its blotches, in blocks. `amount`: from 0 (nowhere) to 1 (nearly everywhere its climate allows). `place`: `inland` (default; fades out toward the coast), `coast` (a band across the shoreline) or `sea` (shallow seas over the continental shelf). |
| `climate` | `[low, high]` temperature and humidity at sea level it stands in; an end at 0 or 1 is open. |
| `map_color` | Its color on worldview's landform map. |
| `shape` | One of the kinds below. Lengths and heights are in blocks. |

| Kind | Fields | Shape |
| --- | --- | --- |
| `terraces` | `lift`, `step`, `flat` (0 to 1) | The ground rises by `lift` and is cut into flat steps `step` high; `flat` is the share of each step that stays flat, so higher values give sheer walls. Mesas, stepped valleys. |
| `spires` | `spacing`, `chance`, `radius`, `height` | Rock towers with steep walls and nearly flat tops, at most one in each square `spacing` wide (`spacing` at least twice the widest radius plus 2). A tower is as tall as its roll times its region's hold at its center, and stands on top of whatever landform won its columns. |
| `canyons` | `lift`, `depth`, `width`, `spacing` | The ground rises by `lift`, then winding steep-walled channels about `width` wide cut `depth` into it, about `spacing` apart (at least four widths). Floors stay above sea level. The river map sees only the raised ground, so a river crossing a canyon keeps the plateau's level there (a known limit), and where a lake reaches a canyon, the cut fills up to the lake's level, so the canyon floor meets the lake dry at the water line. |
| `volcanoes` | `spacing`, `radius`, `height`, `crater`, optional `lava` | Lone cones with a crater (`crater` is its radius as a share of the foot's, up to 0.6), at most one per square `spacing` wide. A cone stands whole where its center is in the region, on top of any other landform. With `lava`, a common center height anchors the crater and its flat fluid surface. `fluid` names a fluid definition, `fill` is the lowest and highest share of the depth from floor to rim (0 to 1), `overflow_chance` is a chance from 0 to 1, and `flow_width` is the smallest and largest outlet width (2 to 24 blocks). Each cone's seed chooses its own level or an overflowing outlet cut through the rim and down the flank. |
| `dunes` | `height`, `spacing` | Wind-shaped sand ridges `spacing` apart (at least three heights): a long windward slope, a short steep lee side, crests that bend, heights that vary from ridge to ridge. One wind direction per landform. Give the biome `strata` of sand so a steep lee side stays sand. |
| `sea_cliffs` | `height`, `stack_spacing`, `stack_chance`, `stack_radius` | On a `coast` region: the land rises to a cliff top `height` above sea level right behind a narrow beach, and sea stacks (towers like spires, nearly as tall) stand in water up to 14 blocks deep, shrinking from 7 blocks down. |
| `fjords` | `lift`, `depth`, `width`, `spacing` | On a `coast` region: the land rises by `lift` into walls behind the shore, and winding channels (the canyons' kind) cut `depth` below sea level, so the sea runs inland between them, and on out under the sea. The river map sees neither the walls nor the channels (it would lay rivers across the walls at their height, standing as water over the channels), so a river cuts its own gorge through the walls. |
| `atolls` | `spacing`, `radius`, `ring_width`, `lagoon_depth` | On a `sea` region: rings of low islands (2 blocks above the sea, so shore) with a few gaps, around a lagoon `lagoon_depth` deep, the reef dropping steeply outside. Like volcanoes, at most one per square `spacing` wide (at least twice the largest radius plus the ring width plus 90), whole where its center is in the region. |
| `sinkholes` | `spacing`, `chance`, `radius`, `depth` | Round pits with steep walls (spires upside down), at most one per square `spacing` wide. A pit reaching below sea level fills with water: a cenote. The river map sees no pits. |

A new kind is one `LandformShape` variant in `crates/content/src/world/landform.rs`, one file in `crates/worldgen/src/generate/landforms/` with its `LandformKind`, and one line in `LandformEntry::new`.

## Features (`definitions/features/`)

Every feature has an `id`, a `name`, a `weight` (how often a layer picks it) and one `shape`. A feature reaches at most 24 blocks from where it stands.

| Shape | Fields | Shape |
| --- | --- | --- |
| `tree` | `log`, `leaves`, `trunk_height`, `trunk_width` (1 to 3), `crown`, `crown_radius` | Crowns: `round` (birch), `cone` (spruce, redwood), `blob` (oak, maple), `umbrella` (acacia, jacaranda), `droop` (willow: strands of leaves hang from its edge), `palm` (fronds arch out and down), `none` (dead trees). Giant mushrooms are trees with a mushroom stem and cap. |
| `boulder` | `blocks`, `radius` | A lumpy rock of a random mix of `blocks`. |
| `spire` | `bands`, `band_height`, `height`, `radius` | A pillar narrowing to its tip (hoodoos, termite mounds, calcite cones). |
| `fallen_log` | `log`, `length` | A trunk lying on the ground. |
| `bush` | `leaves`, `radius` | A low clump of leaves. |
| `pool` | `water`, `rim`, `center`, `radius`, `depth` | Water in a round bowl sunk into gentle ground, ringed by one-block `rim` rings from the inside out (the first also lines the bowl), with an optional `center` block at the bottom (the thermal vent that steams). A pool skips spots steeper than its rims reach down (3 blocks across its width). It is carved before other features, so a tree in it keeps its trunk, and it stays inside its own grid cell, so two pools never meet. Hot springs, oases. |

A new shape is one `Shape` variant in `crates/content/src/world/feature.rs`, one kind and drawing in `crates/worldgen/src/generate/features/`, and one line in `FeatureEntry::new`.

## Where the biomes came from

The biomes added in October 2026 take their themes from the Minecraft mods Biomes O' Plenty, Oh The Biomes We've Gone and Terralith, merged where they overlap (one Redwood Forest, one Cherry Blossom Grove, one Hot Springs). Only the ideas were taken: the blocks, colors, shapes and numbers are this project's own. All three mods forbid copying their code or assets, and Terralith's license also forbids using its files with AI, so agents work from the ideas and never open Terralith's files.
