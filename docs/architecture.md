# VoxelTech architecture

How the game is built. What the game is lives in [vision.md](vision.md). Build commands live in [AGENTS.md](../AGENTS.md).

## Words we use

| Word | Meaning |
| --- | --- |
| **Voxel** | 1/31 of a block on each side (about 3.2 cm). Voxels exist only inside models (blocks, creature parts), never in the saved world. |
| **Block** | One 1 m cell of the world grid. Players place and break blocks. |
| **Block type** | The definition of a kind of block: its voxel model (31 by 31 by 31), its material, its behavior. Stone, copper ore and an electric furnace are block types. |
| **Variant** | One placeable form of a block type: `voxeltech:log/birch` is the birch variant of `voxeltech:log`. The world places and saves variants. Gameplay that asks for a block type accepts all its variants. A block type without variants has one, with the block type's ID. |
| **Chunk** | A column of the world, 15 by 15 blocks wide and as tall as the world. |
| **Section** | One 15 by 15 by 15 block cube of a chunk. The unit we generate, store, send and mesh. |
| **World** | One playable place (Terra, a moon, a generated planet), made from a world type and a seed. |
| **World type** | The definition of a kind of world: its size, height, terrain, climate, biomes, caves and ore veins (`definitions/worlds/`). |
| **Biome** | A kind of place (plains, jungle, frozen ocean): its surface and soil blocks and its feature layers (`definitions/biomes/`). |
| **Feature** | Something standing on the ground: a tree, boulder, spire, fallen log or bush (`definitions/features/`). |
| **Vein** | A GregTech-style ore vein: a wide, flat body of mixed ores, sometimes showing on the surface as big ore-flecked rocks (`definitions/veins/`). |
| **Material** | A substance like copper or steel. One material definition creates all its forms (ore, dust, ingot, plate, ...). |
| **Item** | Anything that sits in a slot of a container (`definitions/items/`). |
| **Container** | A set of item slots the server holds: a player's backpack, what they wear, later a machine's inputs. |
| **Entity** | A creature (the player, a pig, later more animals and mobs): its hitbox, how it moves, and its model of parts with joints, each riding on a parent (`definitions/entities/`). |
| **Animation** | How a kind of creature moves (`definitions/animations/`): formulas per part over inputs that say what it is doing (walking, falling, looking around), in weighted layers. Similar creatures share one. |
| **Wearable** | One layer of what a creature looks like, painted onto its parts in one slot: a skin, a haircut, a shirt, armor (`definitions/wearables/`). Worn items show a wearable. |
| **Mob** | A living creature, hostile or not. |
| **Registry** | The list of all definitions of one kind (block types, items, materials, mobs, world types). |
| **Operator** | A player allowed to use cheat commands (game modes, flying, god mode, forcing the weather) and make others operators. The first player to join a world becomes one; the server owner always is. That suits solo play only: before running a public server, replace it with an admin list the server owner sets (see Open decisions). |
| **Weather type** | A kind of weather (clear, rain, sandstorm): its clouds, darkness, fog, wind and precipitation, and the conditions where it happens (`definitions/weather/`). A world layers its types from the base weather up. |
| **Weather effect** | Something that happens now and then in some weather, such as lightning or a tumbleweed (`definitions/weather_effects/`). |
| **Precipitation value** | How often a place gets rain or snow, from 0 to 100 (about the share of time): the world's base times its biome's factor times a regional map. |
| **Game mode** | Survival or creative. Creative turns on flying, god mode (no damage) and invisibility to creatures, breaks blocks at once and opens the creative inventory. |

## The pieces

```mermaid
flowchart LR
  subgraph host[Host machine: the player's PC in solo, the server later]
    db[(SpacetimeDB<br/>server module in Rust<br/>source of truth)]
    gen[World generator<br/>native Rust, all cores]
  end
  game[Unreal game<br/>C++, renders and sends input]
  game -- calls reducers --> db
  db -- table updates --> game
  gen -- writes sections --> db
  db -- which areas players need --> gen
```

- **SpacetimeDB server module** (`spacetimedb/`, Rust compiled to WebAssembly). It holds the world and decides every change. Players call reducers, and reducers check `ctx.sender()`.
- **World generator** (`crates/worldgen`, native Rust). A separate program that generates sections on every CPU core and writes them into the database through the `submit_sections` reducer, one call per chunk column (one update for the game instead of one per section). It connects with the official Rust client library as the **server owner**: the identity that first published the database (recorded by `init`). The module accepts section writes only from that identity.
- **Unreal game** (`Source/VoxelTech/`, C++). It shows the world, sends player input as reducer calls, and never decides game state. The horizon calls the shared worldgen library through `crates/bridge` to mesh far terrain locally from the server's seed and definitions.

### Solo and multiplayer

- **Solo (planned):** the game will start a hidden local SpacetimeDB server (`spacetimedb-standalone.exe`) and the world generator, publish the module, then connect like any player. Today you start the server and run `worldgen` by hand (see HOWTOSTART.md).
- **Multiplayer (later):** a server program starts the same two pieces on a server, and players join it.
- Solo is multiplayer with one player. No feature may take a solo-only shortcut, such as the game deciding state locally.

## Facts about SpacetimeDB that shape the design

Checked against SpacetimeDB 2.12 sources and docs on 2026-10-15.

- **One thread per database.** Reducers of one database run one at a time, and a reducer cannot start threads. Anything slow inside a reducer stalls every player in that world.
- **All tables live in RAM**, with a log on disk. Whatever we store costs memory for as long as it exists.
- **Reducers must be deterministic** and cannot read files or the network. Content definitions are therefore compiled into the module at build time.
- **Fixed ticks** come from scheduled tables (for example every 50 ms for 20 ticks per second). Missed ticks are skipped, not replayed.
- **Binary columns** of a few kilobytes per row are fine. One section of 16-bit block IDs is 6.6 KB before compression.
- **License:** the Business Source License allows "no more than one SpacetimeDB instance in production". Whether a copy on every player's PC counts is unclear, so the owner will confirm with Clockwork Labs before any public release.

## Content frameworks

The goal is that adding content is one new definition plus its registration, with no edits to the code that uses the registry.

- **Definitions are JSON files** in `definitions/`, one file per definition (`definitions/blocks/rocks/stone.json`). The folder is not named `content/` because Windows ignores case and Unreal would treat it as its own `Content/` asset folder. Definition folders can contain subfolders by concern: blocks group into rocks, ground, plants, wood, lights and ice; biomes group by family, features by shape, wearables by creature, and recipes by material or purpose. File locations do not change definition IDs. The `crates/content` Rust crate recursively loads, checks and registers them, and the server, the world generator and `blocktool` all read content through it. A broken file fails loading with its file name and the reason. The block format is in [blocks.md](blocks.md).
- **One registry per kind:** block types, items, materials, mobs, world types. Recipes and machines join later.
- **Stable IDs with a namespace:** `voxeltech:copper_ore`. Mods will use their own namespace later.
- **Saves use numbers, definitions use names.** The `block_palette` table maps each variant ID to a small number, shared by every world in the database. Numbers are only ever appended, never changed or reused, so adding or removing content never shifts the blocks in an existing save. `init` and the `sync_content` reducer (which the world generator calls at start, because `init` does not run on a republish) add numbers for new variants.
- **Materials create their forms.** Like GregTech, a material definition (color, properties, which forms it has) creates its ore blocks, dusts, ingots, plates and so on. Adding copper is one material entry, not ten hand-made items.
- **Behavior lives in code, referenced by ID.** A definition says "this block type is an electric furnace", and the furnace logic is written once and registered under that ID.
- **One source for every piece.** The server module, the world generator and the Unreal game all read the same definitions. The server uses the gameplay data, the game also uses the visuals.
- **Variants instead of copies.** Blocks that differ only by a layer are one block type with variants, like GregTech's ores (stone plus a material overlay) and GTNH's woods. A model can also start from another block's model (`"base": "voxeltech:stone"`). Later the materials registry generates ore variants from material files instead of listing them by hand.
- **Block models are recipes, not voxel dumps.** A block's model is a short list of shape steps (box, noise, coat, relief, spots) that bake into its 31-cube. An AI or a person writes a block in a few lines and checks it with `blocktool preview`, which renders the same baked voxels the game uses.

## World framework

- A **world type** bundles everything about a kind of world: size (Terra is 300,000 by 300,000 blocks), height, generator, biomes, landforms, ore veins, border. A new planet is a new world type, not new engine code.
- **One database holds every world.** World tables carry a world ID. Moving a player between worlds is then one transaction, so items cannot be lost or copied on the way. The database runs on one thread, which is enough while generation and other heavy work run outside it.
- **Sections:** a `section` row holds one 15-cube as 3,375 palette numbers (0 is air), x fastest, then z, then y. A missing row is all air. `level` 0 is the bottom section. Chunk coordinates run from `-size / 30` to `size / 30 - 1`, so the world is centered on 0. Its `facings` list the blocks that do not face up (a wall torch faces away from its wall), by their index in the section, and its `parts` which part of its block each later cell of a block taking several cells holds (a tall torch's upper half is part 1).
- **Placing blocks** (`docs/blocks.md`, Placement): the game sends the cell and the face the player aimed at; the server decides. A block file's `placement` names the faces a block hangs on (a torch on a top or a side, never under), and the server checks the block behind it is solid. Whatever hangs on a block breaks with it (`world/hanging.rs`). Aiming hits a plant only on its voxels (`VoxelModel::hit_by`, through `vt_terrain_aim_hits`), turned as the game draws it, so a player reaches the block behind a torch. Blocks taking several cells (a 2x1 bed, a 3x3x7 flagpole) will add to the same pieces: the facing they are turned to, a part number beside it, and the same breaking check to remove every part.
- **Terrain shaped after real terrain** (the `realistic` terrain), aiming at the look of Terrain Diffusion without its AI model, so the same seed gives the same world on any machine (Rule 4):
  - **Continents and islands** of many sizes from warped noise, pushed under water near the edge so an ocean rings the map.
  - **A shelf curve** turns "continentalness" into deep ocean, coast, lowlands and highlands, like Minecraft 1.18.
  - **Mountain chains** several kilometers long with eroded ridges along them, and **gullies** carved down the slopes (after Clay John's eroded-terrain technique, which runevision's erosion filter builds on). Steep ground shows bare stone.
  - **Rolling hills** (`hill_height`, `hill_spacing` in the terrain section) on all land, flatter in some areas, fading at shores, rivers, lakes and landforms.
  - **Landforms** reshape some regions on top: terraced mesas, spire fields, canyons, volcanoes, dunes, sea cliffs, fjords, atolls and sinkholes, each in blotches of its own noise within a climate, inland, on the coast or in shallow seas (`docs/biomes.md`). Where two meet, only the stronger shapes the ground.
  - Every step reads only nearby noise, so any column can be computed alone. No system scans the whole world except the coarse river map below, so the world can grow without slowing the start.
- **Climate and biomes** (`docs/biomes.md`): temperature and humidity drift randomly across the map (no north or south), and temperature drops with altitude; a third map, variety, makes biomes of a similar climate take turns in patches. Under any water is an ocean biome, the waterline is a shore biome, and land takes the biome whose climate is closest, or where a landform stands, the closest of that landform's biomes; a biome can require high ground (`above`, snowy peaks, with a wandering lower edge), and an ocean biome can freeze its top water layer (`frozen_water`); since everything under water (sea, lakes, rivers) takes an ocean biome, cold water ices over. Near a border, places take one of the two closest biomes in small clumps, so ground and trees blend over tens of blocks instead of meeting in a line.
- **Ground cover:** each biome lists plants that grow on single blocks (`ground_cover`: plant, chance, clumps, height for stacks such as bamboo, ground or shallow inland water such as lily pads). Each column decides its own plant from its seed, so cover never reaches into another chunk. Indicator plants (copper flower, ironweed, silverbell) grow only above their ore vein, like the vein rocks.
- **Features:** each biome lists feature layers. A layer is a grid of square cells with at most one feature per cell; every layer with the same spacing shares one grid across biomes, so the biome at a cell's spot decides what stands there. Shapes: trees (1 to 3 blocks wide, round, cone, blob, umbrella, drooping willow, palm or bare crowns, up to about 60 blocks tall), boulders, spires (hoodoos, ice spikes), fallen logs, bushes and pools (hot springs, oases). A biome can also scatter patches of other blocks over its surface and show level bands of rock (strata) on cliffs and near the surface. A new shape is one `Shape` variant in `crates/content` and one kind and drawing in `crates/worldgen/src/generate/features/`.
- **Ore outcrops:** some veins push 1 to 3 big rocks out of the ground above them, stone shot through with that vein's ores, so players can tell what lies below.
- **Caves:** caverns (tens of blocks across, sized by the world's `caves` section) that open up with depth, plus winding tunnels where two 3D noise surfaces cross. They stay below the ground's roof and well under any water, except at cave mouths: on some steep hillsides caves break through to the surface. Ravines cut long, narrow cracks down from the surface. Dry for now (no water or lava in caves).
- **Water:** everything open below sea level is the world's liquid (`"liquid": true` blocks). Rivers and lakes come on two levels. A drainage map is built once per world from the seed: a coarse grid of the terrain (cells 256 blocks wide, about 2 seconds at 300,000 blocks) drains to the sea, flow adds up downstream, and enough flow carries a river. Deep basins hold lakes; a river cuts through the rim of a shallower one. Near a river, each chunk works out its bends from the seed and the two cells it runs between, so no chunk waits for another.
- **Spawn:** the world generator picks dry, gentle ground near the center and records it in the `world_spawn` table (the server knows no terrain). Only new players start there: everyone else comes back where they left (`player_location`), or where an operator moved them with `/tp`. An operator's `/newworld <world> [seed]` replaces the whole map (players' builds too) with the one another seed grows; once the world generator has stored the new spawn area and recorded its spawn, every player in that world lands there.
- **The world border:** a warning when the player gets close, death if they stay outside. The server enforces it (it owns player positions). Terrain past the border is still generated for viewing only.

### Generation without stalls

Minecraft lags because generation shares the main server loop, chunks wait for their neighbors, every generated chunk is saved, and players outrun the generator. Our rules:

1. **Never on the database thread.** The world generator does the work on every core. The database only stores finished sections.
2. **A pure function.** The same seed and position always give the same blocks. Trees, ore veins and structures are decided from a seed for their area, so a chunk never waits for its neighbors. Any number of chunks can generate at once, and regenerating gives an identical result.
3. **Nearest first, ahead of the player.** A priority queue serves the chunks closest to each player first, then in the direction they move. Spawn is generated before the first player arrives.
4. **Nothing waits.** If a nearby section is not ready, far terrain stands in until it arrives. The game keeps ticking. The one exception is the ground under the player: a player teleported to, or returning to, land not stored yet is held in place until it arrives, so they never fall through it.
5. **Keep only what players changed.** Sections a player changed are stored forever. Untouched sections are a cache around players, dropped when nobody is near, and regenerated identically when needed.

## Rendering

- **Target: 144 fps on an RTX 5080.**
- **Flat base, details on top.** A solid block fills its whole cube, so neighbors always touch: each visible face is one flat quad (2 triangles) drawn with `/Game/Terrain/M_VoxelTerrain` (made by `Tools/assets/setup_editor_assets.py`), showing its tile. Blocks tile, so same-kind neighbors read as one surface, with a faint world-space tint against repetition. Where two blocks named in each other's `blends_with` meet on one surface, their textures mix across the edge in clumps a few voxels wide (each face carries its four flush neighbors' tiles in UV2 and UV3 and which of them blend in its vertex color). Raised details (bumps, moss, pebbles, grass tufts, up to 8 voxels) are drawn on a shell quad 8 voxels above each face with `/Game/Terrain/M_VoxelDetails`, which walks the view ray texel by texel down through the details' heightfield (a hit is a detail's top or the wall the ray came in through) and continues into flush neighbors; farther on it assumes the ground goes on like the last block it crossed. Each face's details are one pattern 4 by 4 blocks wide (`DETAIL_PATTERN_BLOCKS`), which the shader lays over the world by the block's position, so the ground repeats every 4 blocks instead of every block; the shells cast no shadows, fade out toward `voxel.Terrain.DetailDistance`, and chunks wholly past it do not draw them. Collision is the flat faces, only on the 3 by 3 chunk columns around the player, its saved spot and spawn (cooked on worker threads, and given or taken when a column enters or leaves that set without meshing it again): walking reads blocks, so only the third-person camera hits it.
- **Light.** A block with `light` (docs/blocks.md) gets an Unreal point light per placed block, owned by its chunk actor (`AVoxelChunkActor::ShowLights`, kept across rebuilds so lights never blink), of its color, reaching its level in blocks, `voxel.Terrain.LightBrightness` candela per level, with shadows, off past 50 m. Solid blocks with light are meshed apart (`lit`) into a chunk component that casts no shadows, so their light leaves their own block. Its glowing voxels shine: solid blocks through tile atlas texels with alpha below 255 in `M_VoxelTerrain`, models (a torch) through vertex alpha in `M_VoxelGlowModel`, which does not sway. The level (1 to 15, Minecraft's scale) is meant for spreading light block by block later.
- **Tile atlas:** one 32 by 32 tile per block face (the 31 by 31 voxels plus one padding texel), with its own mip chain so tiles never blend; faces of blocks with `random_rotation` (top and bottom only, marked in the vertex color's green) show their tile a random quarter turn around, picked by the block's position. A separate details atlas holds one 125 by 125 tile per face of each block with details (its whole 4 by 4 block pattern plus a padding texel; color, and detail height in alpha; no mips, since details are only read up close). The game builds both at startup from the definitions the server sends (`definition_file` table), with the same Rust code as blocktool (`crates/mesher`, linked through `crates/bridge`).
- **Why not real voxel geometry.** `meshstat` measured every voxel face as geometry, merged by shape: 19.6 million triangles for the 3 by 3 chunk columns around spawn, against 46 thousand flat ones. So voxel detail lives in the materials.
- **Liquids are their own surface.** A liquid block shows a face only where it meets air. The game draws liquid faces with `M_VoxelWater` (waves, shallow-to-deep color, foam where water touches blocks, refraction, Lumen reflections), without collision, and tints the screen while the camera is in a liquid.
- **Leaves up close.** Within `voxel.Terrain.DetailDistance` (50 m by default) the leaves material steps each pixel's view ray through the block's 31-cube of voxels, read from the voxel atlas (`crates/mesher/src/atlases/voxel_atlas.rs`), so leaves show real holes and ragged outlines on flat faces.
- **See-through leaves.** Leaves (any non-opaque block that is not a liquid or plant) hide nothing, so a crown shows its inside, and their flat faces use `/Game/Terrain/M_VoxelLeaves`, which cuts out the gaps (tile alpha 0 where no voxel lies within 4 voxels of the face).
- **Plants as instances.** Plant blocks are not part of the chunk mesh: each kind's voxel model becomes one static mesh at startup, and each chunk draws its plants as instances of it (`/Game/Terrain/M_VoxelPlant`, wind in the material), hidden past 150 m, without collision. Walking reads `passable` from the definitions, so you walk through grass but not cactus.
- **One actor per chunk column.** All sections of a chunk column are merged into one procedural mesh, so the GPU gets few, large meshes. A changed section re-meshes itself and the sections touching it, then their columns are re-merged.
- **Warm-up:** for about 8 seconds after terrain loads, Lumen and ray tracing build their data for the new meshes, and the frame rate is lower. The playtest check measures after that.
- **Sections are meshed on worker threads,** never on the game thread. A face between two blocks is skipped when the neighbor is opaque; see-through blocks (`"opaque": false`, such as leaves) hide only their own kind.
- **Crisp voxels:** the atlas is point-sampled, so voxel colors stay sharp.
- **Lighting:** Lumen with hardware ray tracing. Runtime meshes have no distance fields, so software Lumen cannot see them. Unreal cannot build Nanite meshes at runtime.
- **Far terrain in a quadtree.** Each node has 2 by 2 children. Level `k` covers `15 * 2^k` blocks with a 15 by 15 sample grid; sample spacing is `2^k` blocks. Root level 13 covers 122,880 blocks per node, and root nodes are clipped to the world border. The default covers the whole world. Selection uses the camera's three-dimensional distance, viewport and projection; `voxel.Horizon.PixelError` controls the projected cell size (4 pixels by default, the Distant Horizons look). `voxel.Horizon.ErrorLOD 1` lets flat land keep cells twice that size and splits on measured height error instead. Offscreen terrain keeps a coarser fallback, with fine coverage around the player.
- **Replace coverage before retiring it.** Refining keeps a parent until its children cover it, then releases redundant intermediate meshes. Coarsening keeps cached children until the replacement parent uploads. Fully rendered chunks leaving the detailed radius remain visible and masked until their horizon replacement is ready. A refined tile starts in its parent's shape and settles into its own over a quarter second (`voxel.Horizon.Morph`).
- **A dithered seam, as in Distant Horizons.** Over the last eighth of the detailed radius (48 m at the default 384 m) far terrain fades in over the detailed chunks with a 4 by 4 ordered dither, and covers them fully out to 30 m past the radius, so the handoff is a band around the player instead of column-shaped edges. There it is drawn 3% of its distance nearer the camera, along each view ray so it keeps its pixels, which makes it win over the chunks it replaces; something standing within that margin in front of it in the band (a creature) can be dithered too. Detailed chunks stay opaque and unchanged; the cost is on the far side: chunk columns reaching the band keep their level 0 far tiles (`DropSeamColumns`) instead of handing them to the detailed terrain, a ring of a few hundred extra tiles in the mesh budget. The band follows the radius the horizon gives `SetDetailView` (`DetailSeam` in `MPC_Horizon`, set by `UpdateSeam`), so under rock, where every received column is drawn, there is no seam. From high above, where fewer columns reach the radius, the band can miss the chunks' edge.
- **Every cell is a block column, at every level.** A cell is a flat top at its sampled column height with walls down to lower neighbors, in the top block's colors (its top face on top, its side face on the walls), never interpolated: coarse cells read as big blocks, as in Distant Horizons. Equal neighbors along a row share one top. Walls on a tile's edge reach two strides lower, or as far as the tile's own relief, so they stay under a coarser neighbor's columns. Trees and rocks are sparse occupied boxes at their actual footprint through sample spacing 16 (horizontal bins at most 8 blocks, vertical bins at most 4). Past that the ground stays at its true height, and forest crowns are a separate closed slab in the leaves' colors (top, underside and sides) over the tile's own cells: it does not move with the morph and never sits on water, ice or edited columns.
- **Far terrain is the generator plus players' edits.** Every sample is the column of the same `WorldPlan` as worldgen, with the blocks of any section players edited at that spot laid over it level by level. Stored sections nobody edited equal the generator's output, so this is exact everywhere and never depends on which sections the game has loaded. The horizon keeps its own map of edited sections from the `section` table (rows with `edited` set, which the game receives across the whole world) and re-meshes only the tiles around an edited section when it changes; other section rows arrive and leave as the player moves and never touch the horizon. An edited sample also hides the predicted trees and rocks in its cell.
- **Far meshes have bounded work and residency.** Defaults are 4 workers, 2 tile uploads per frame, a 512 MiB tile mesh budget, and a 384 m detailed-terrain radius. Far meshes have no collision or ray-tracing participation. Their materials light vertex colors with the near land's lights: the sun and the moon's light through the atmosphere, and the sky light's captured sky, so sunset colors, clouds, storms and night come from what the sky actor sets, never from a formula of their own. A quantized per-block grain runs within 1 km; far water adds animated wave normals and mirrors the sky light toward grazing angles (Fresnel, 7.2% head on, like near water's specular 0.9). Every tile shares one material instance per kind. Detailed authoritative terrain remains available if the horizon generator or materials cannot start.
- **Creatures are real voxels.** A creature part is real voxel geometry (exposed faces merged by color, colors in the vertex colors, `M_VoxelEntity`): a person is a few thousand triangles, so no atlas or relief is needed. The game re-meshes a creature when what it wears changes.
- **Look:** Unreal's sky atmosphere, volumetric clouds, dynamic lighting and shaders. Which lighting system works best on generated meshes is measured, not assumed.

## Weather

How it works and the definition formats: [weather.md](weather.md).

- **A pure function, like generation.** The weather at a place and time comes from the world's seed, the position, UTC time and two server tables (`forced_weather`, `weather_offset`), with the code in `crates/weather` shared by the game (through the bridge), the server (to answer `/weather`) and worldview. Every player sees the same weather and the server sends nothing per frame (Rule 10).
- **Places have a character.** Biome factors times regional wind and precipitation maps make some deserts windy and some forests dry, so where players settle matters. Storm systems are noise drifting with the prevailing wind; layered weather types turn the local storm depth, wind, temperature and humidity into the weather.
- **Unreal draws it.** The engine's volumetric cloud material (coverage, density, storm clouds), height fog with volumetric fog, the sun and sky light dimmed by storms; precipitation as quads moved through a box around the camera by a vertex shader (`M_VoxelPrecipitation`), hidden below the roofs read from the loaded blocks; wind for plants and leaves from a material parameter collection and a weather map texture around the camera, so sway differs by place; lightning bolts as camera-facing ribbons with a light; generated sound. Niagara was not used: its systems can only be authored by hand in the editor here, and the shader approach stops rain exactly under voxel roofs.
- **Effects are a registry.** Each effect kind (lightning, roll) has one game handler (`IVoxelWeatherEffect`) registered under its name, which reads the kind's settings (passed through the weather library and the bridge as JSON). A new kind is an `EffectKind` variant (its settings and checks), one handler and one registration, plus its definition files.

## Day and night

How it works, a world's `sky` section and `/time`: [sky.md](sky.md).

- **One clock, a pure function.** The time of day and where the sun and moons stand come from the world's `sky` section, UTC time and one server row (`world_clock`, an offset operators move forward with `/time`), with the code in `crates/sky` shared by the game (through the bridge) and the server. Every player sees the same sky and the server sends nothing per frame (Rule 11).
- **Each world its own sky.** Day length, daylight, the sun's height and any number of moons are the world file's `sky` section; a world without one keeps a fixed sun. Moons stand where their phase puts them, as the real moon does.
- **Unreal draws it.** The sky atmosphere with the sun and the moon as its two lights, volumetric clouds lit by both, a sky light capturing the changing sky, and the CelestialVault plugin's moon material, star catalog and Milky Way dome (its time-of-day actor is not used: it shows Earth's real sky and calendar).
- **One owner of light.** The sky (`AVoxelSkyActor`) owns the sun, the moon's light, the sky light and exposure; the weather passes how dark storms make it and when lightning flashes, and keeps fog and clouds.

## Effects

How they work and the definition format: [effects.md](effects.md).

- **Only for show, only in the game.** Effects (`definitions/effects/`) are particles, small voxel shapes made of voxels as big as a block's (a leaf, a chunk, a puff, a single voxel), run by `crates/effects` in the game through the bridge. The server carries the files but never runs an effect, and each player rolls their own particles. The server holds the state (which blocks stand where); the game plays what it implies.
- **Blocks play them; anything can play one once.** A block's `effects` names what it plays on and on near the camera and once when it breaks; the game finds those blocks while meshing, like plants and lights, and sees breaks by comparing a section's old and new blocks, so every player sees them. `UVoxelEffectsSubsystem::Play` is the entry point for items, spells and attacks.
- **One batch per shape, no sorting.** The particles of each shape are copies of its voxel mesh in one batch (`AVoxelEffectsActor`, `M_VoxelEffect`), moved and tinted by the GPU from a float texture the effects fill each frame, with a budget per shape so one effect never crowds out another. Solid particles fade by dropping pixels by a noise; see-through ones (smoke) are blended (`M_VoxelEffectSeeThrough`). Niagara was not used: its systems can only be authored by hand in the editor here, while these are JSON files with a preview (`blocktool preview <effect>`).
- **Flicker belongs to the light.** A block light's `flicker` dims its point light and its model's glowing voxels together, by the same formula in C++ and in the material.

## Simulation

GTNH bases run thousands of machines and pipes. At 20 ticks per second, that cannot all run on the database's single thread one block at a time. Two principles hold whichever way we go:

- **Do not tick what you can compute.** A machine running a recipe stores when it started and how long it takes. The finish is one event, not hundreds of ticks.
- **Networks, not blocks.** A pipe or cable network is simulated as one network, not as each pipe block.

Where the rest of the simulation runs (inside the module, or in a native program like the generator) is open.

### Movement

- **One movement code for the game and the server.** `crates/movement` moves a creature's box hitbox (square footprint, from its entity file) through the block grid one axis at a time, at a fixed 60 steps per second, with the world's gravity and air drag (`physics` in the world file). It uses only basic arithmetic and square roots (exactly rounded on every machine) in 64-bit floats, so the game and the server module get the same result. The game runs it now (through the bridge) and smooths the drawn position between steps; the server will run it to check moves when it owns player positions.
- **A new way to move** (flying, swimming) is a new `movement` variant in the entity file plus its step in `crates/movement`.

## Rules that must stay true

| Rule | How we hold it |
| --- | --- |
| Rule 1: the server decides every change. The game only asks. | Reducers check `ctx.sender()` before mining, placing, damage, game mode or gamerule changes, and refuse world changes from spectators. Only the server owner (the world generator) writes sections, only inside the world, only with numbers in the palette, and only for the world's current seed (`submit_sections`, `set_spawn`). |
| Rule 2: solo runs the same server as multiplayer. | No game-side shortcut that decides state. |
| Rule 3: nothing heavy runs on the database thread. | Generation, and anything else slow, runs in native programs. |
| Rule 4: same seed and position, same blocks. A chunk never waits for its neighbors. | Features are decided from area seeds, never from neighbor chunks. |
| Rule 5: new content is one definition plus its registration. | Registries per kind. Nothing outside a registry switches on a specific block, item or world. |
| Rule 6: only operators change gamerules, game modes, the weather and the time. | Chat commands marked for operators (`/gamemode`, `/fly`, `/god`, `/invisible`, `/tp`, `/setblock`, `/op`, `/deop`, `/newworld`) check the operator list before running; `/weather <preset>`, `/wind <n>`, `/precipitation <n>`, `/time set` and `/time moon` check it before changing anything (asking without arguments is open to all); `creative_take` checks the caller's game mode. |
| Rule 7: adding or removing a block never changes the blocks in an existing save. | `block_palette` numbers are only appended, never changed or reused. |
| Rule 8: a broken definition file is rejected with its file name and the reason. | `crates/content` checks every file on load; `blocktool validate` and the server build both fail on a bad file. |
| Rule 9: only the server moves items, and only between containers the caller owns. A slot never holds an item it does not accept. | `move_stack` and `quick_move` check the owner of both containers and what the target slot accepts (an equipment slot takes only an item worn there). The game draws slots from the server's tables. |
| Rule 10: every player sees the same weather. | Weather is computed from the seed, position, UTC time and the server's weather rows only (`crates/weather`); the game keeps no weather state of its own. |
| Rule 11: every player sees the same time of day and the same moons. | The sky is computed from the world's `sky` section, UTC time and the `world_clock` row only (`crates/sky`); `/time` only moves that row forward. |

## What exists today

- `spacetimedb/src/`: the `player` table (online or offline), the `server_owner`, `block_palette`, `definition_file`, `world`, `world_spawn` and `section` tables, the `new_map` table (a world whose map `/newworld` is replacing: `clearing` while the server-only `clear_old_map` timer removes the old sections, 500 per transaction, then waiting for the world generator's new spawn) and its `clearing_timer`, and the `sync_content`, `submit_sections`, `set_spawn` and `clear_sections` reducers. `build.rs` embeds `definitions/` and fails the build on a broken file.
- `spacetimedb/src/players/`: players, their names, operators, game modes and abilities (`player_abilities`), and where each player is (`player_location`, reported by the game about ten times a second; the server does not check movement yet).
- `spacetimedb/src/weather/`: forced weather and weather offsets (`forced_weather`, `weather_offset`), and the weather at a place for `/weather`, `/wind` and `/precipitation` (`chat/commands/weather.rs`).
- `spacetimedb/src/sky/`: each world's clock offset (`world_clock`), moved forward by `/time` (`chat/commands/time.rs`).
- `crates/weather/`: the weather at any place and time; `crates/worldgen` gives it climate and biome cheaply (`ClimatePlan`, no river map). `definitions/precipitation/`, `definitions/weather/`, `definitions/weather_effects/`: rain, snow and dust; clear, overcast, mist, rain, snow, thunderstorm and sandstorm; lightning and tumbleweeds.
- `Source/VoxelTech/*/Weather/`: `UVoxelWeatherSubsystem` (builds the weather from the server's seed and definitions, again when the `world` row's seed changes, eases it at the camera, feeds `MPC_Weather` and `RT_WeatherMap`, plays effects), `AVoxelWeatherActor` (fog and clouds, precipitation, sound), effect handlers in `Effects/`. Assets: `Tools/assets/setup_weather_assets.py`.
- `crates/sky/`: the time of day and where the sun and moons stand. `definitions/worlds/terra.json` `sky`: a 60-minute day, about two thirds daylight, one moon on an 8-day cycle.
- `Source/VoxelTech/*/Sky/`: `UVoxelSkySubsystem` (builds the sky from the server's definitions, reads `world_clock`, works out the daylight), `AVoxelSkyActor` (sun, moon light, sky light, exposure, moons, stars and the Milky Way from the CelestialVault plugin's content).
- `spacetimedb/src/chat/`: chat messages for everyone, private replies (read through the `my_chat_reply` view), and the command registry (`commands/`).
- `spacetimedb/src/world/edit.rs`: `break_block` and `place_block`, which check reach, what is there, what holds it up (the face aimed at, for blocks that hang), who is in the way and, in survival, the hotbar item used or the block given; and `put_block`, the operators' `/setblock` (with an optional facing), which skips reach and cost but refuses land not generated yet. Edited sections are marked so generation never overwrites them. `world/hanging.rs` breaks what hung on a block that went; `set_world_seed` gives a wiped world its old seed back.
- `spacetimedb/src/items/`: the `container` and `item_stack` tables, the `move_stack` and `quick_move` reducers, and each player's backpack and equipment, created on their first connect wearing the player entity's starting items.
- `definitions/veins/`, `definitions/features/`, `definitions/biomes/`, `definitions/worlds/`: eight GregTech-style mixed veins (carbon, iron, copper, tin, nickel, galena, bauxite, salt), 34 features (12 trees, boulders, spires, fallen logs, bushes), 21 biomes (temperate, hot, cold, peaks, shores, oceans), and Terra (the home world: 150,000 blocks wide, 510 tall, sea level at 180, realistic terrain).
- `definitions/entities/`, `definitions/wearables/`, `definitions/items/`: the player (see [entities.md](entities.md)), its default appearance (fair skin, blue eyes, blond hair, a diaper) and its starting clothes (flannel shirt, jeans, work boots).
- `definitions/blocks/`: ground and stone (stone, granite, basalt, mossy stone, dirt, coarse dirt, podzol, mud, grass, savanna grass, jungle grass, sand, red sand, sandstone, red sandstone, gravel, terracotta in six colors, snow, ice, packed ice, bedrock), water, log and leaves (oak, birch, spruce, acacia, jungle, dark oak) and 25 ores on stone.
- `crates/content/`: loads, checks, registers and bakes content definitions.
- `crates/effects/`, `definitions/effects/`, `Source/VoxelTech/*/Effects/`: visual effects (the torch's fire, falling leaves, debris of broken blocks), run by `UVoxelEffectsSubsystem` and drawn by `AVoxelEffectsActor`; see [effects.md](effects.md).
- `crates/blocktool/`: checks every definition file and renders PNG previews of blocks, creatures and effects.
- `crates/movement/`: creature movement, shared by the game and (later) the server.
- `crates/picture/`: draws voxels into pixels: blocktool's previews and the game's item icons.
- `crates/worldgen/`: the generator, as a library (`generate`) and a program that generates the area around spawn and stores it.
- `crates/worldview/`: draws maps of the generation (terrain, surface, a landscape with every tree and rock drawn from above, biomes, climate, drainage, caves, cave mouths and ravines, ores, features, cross-sections, statistics) into `Saved/WorldView/Current/index.html`, with the generator's own code. `--at x,z` adds a 1 km view anywhere. Generation is a pure function of seed and position; veins stay inside their grid cell and features are decided per cell, so a chunk never waits for a neighbor.
- `Source/VoxelTech/*/Connection/`: `UVoxelConnectionSubsystem`, which connects the game to the database when it starts and subscribes to every table except `section`, of which it receives only the sections players edited (anywhere in the world). New tables are included after `spacetime generate` without a code change.
- `Source/VoxelTech/*/Horizon/` and `crates/bridge/src/horizon/`: far-terrain selection, streaming and meshing from the worldgen library, with the sections players edited laid over the generated terrain. Detailed chunks near the player cover it (`UVoxelTerrainSubsystem::SetDetailView` and `GetRenderedChunks`), and the horizon shader masks their visible coverage. Far tiles are cached on disk per seed and definitions (`Saved/HorizonCache/`); when the `world` row's seed changes, the horizon drops every tile of the old seed, in memory and on disk, and builds its generator for the new seed without a restart. Its materials come from `Tools/assets/setup_horizon_assets.py` (`Content/Horizon/`). `voxel.Horizon` enables it; tuning variables are `voxel.Horizon.PixelError`, `voxel.Horizon.ErrorLOD`, `voxel.Horizon.Distance`, `voxel.Horizon.DetailDistance`, `voxel.Horizon.Workers`, `voxel.Horizon.Uploads`, `voxel.Horizon.CacheMiB`, `voxel.Horizon.PrefetchSeconds`, `voxel.Horizon.Morph` and `voxel.Horizon.DiskCache`.
- `Source/VoxelTech/*/UI/VoxelLoadingScreenSubsystem`: the first-load screen (connecting, loading with a progress bar, or why it is stuck), fading out once the player stands at spawn. It only reads `UVoxelTerrainSubsystem::GetLoad()`.
- `Source/VoxelTech/*/Terrain/`: `UVoxelTerrainSubsystem` (keeps the home world's sections it receives, meshes them on worker threads, places the player at spawn), `UVoxelSectionCells` (receives the sections near the player), `AVoxelChunkActor` (one procedural mesh per chunk column), `AVoxelWaterViewActor` (the underwater tint) and `FVoxelTerrainCore` (the Rust library). The game never holds the whole world: it subscribes to sections in cells of 8 by 8 chunk columns, those within the detail range plus 2 columns of the player (where it waits to arrive, before it arrives or after the server moves it), and ends a cell 8 columns past that, which unloads its sections and their meshes. At most 2 cells wait for the server at once, nearest first, so their arrivals land in different frames; each arrival subscribes the next. The first load, spawn and every arrival wait until the cells around that spot have arrived and their columns are meshed. Farther land is the horizon's.
- `Source/VoxelTech/*/Player/`: `AVoxelCharacter` (WASD, Left Ctrl or double-tapped W to sprint, mouse, Space, F5 for first person, behind or front views, Tab or E for the inventory, middle click to pick the block aimed at, F1 to hide the HUD, F2 for a screenshot, F3 for frame stats, F11 for full screen; input built in code, the controls listed in its class comment) and `AVoxelGameMode`.
- `Source/VoxelTech/*/Entity/`: `UVoxelMotionComponent` (moves a creature with `crates/movement`) and `UVoxelBodyComponent` (its voxel parts, placed every frame by its animation file through `crates/animation`, and its own body yaw).
- `Source/VoxelTech/*/Gameplay/`: `FVoxelGameplayCore` (the Rust gameplay library: creatures, items, movement) and the subsystem that builds it from the server's definitions.
- `Source/VoxelTech/*/Items/`: `UVoxelItemsSubsystem`, the player's containers as the server holds them, and move requests.
- `Source/VoxelTech/*/UI/`: the screen framework, after modern GregTech's ModularUI 2: `UVoxelScreenSubsystem` opens a `FVoxelScreen`, which declares its layout from shared widgets (`SVoxelPanel`, `SVoxelItemSlot`, `SVoxelSlotGrid`, `SVoxelBevel`) bound to server data, in one theme (`FVoxelTheme`, see [design.md](design.md)). A machine screen is a new `FVoxelScreen`.
- `Source/VoxelTech/*/Inventory/`: the inventory screen (what the player wears, beside their backpack and hotbar) and the creative inventory.
- `Source/VoxelTech/*/Chat/`, `Building/`, `Hud/`: the chat and its screen, aiming at blocks and asking to break or place them, and the HUD (`SVoxelHud`): a ring crosshair at the middle with the break progress under it, the look-at panel at the top middle (`Hud/Look/`: what the crosshair is on, described by the mode `voxel.Hud.LookInfo` names), the minimap at the top right with the world strip under it (time, weather, temperature, humidity, wind), the stat bars at the bottom right, the chat lines at the bottom left, and the craft strip over the hotbar at the bottom middle.
- `Source/VoxelTech/*/Map/`: the minimap (`SVoxelMinimap`, placed by the HUD) and its picture (`UVoxelMapSubsystem`): the 300 by 300 block columns around the player, read from the loaded sections, north up.
- `crates/mesher/`, `crates/bridge/`: section and creature meshing and the tile atlas, and the C library Unreal links.

## Open decisions

| Decision | Needed before |
| --- | --- |
| Where machine and pipe simulation runs at GTNH scale | The first machine |
| How mods would load content and code (content is compiled into the module for now) | The modding kit |
| How a public server names its operators: today the first player to join becomes one (`players/operators.rs`), which fits solo play only. Likely an admin list the server owner sets (vision.md). | Running a public server |
