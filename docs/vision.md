# VoxelTech vision

What the game is and how it plays. How it is built lives in [architecture.md](architecture.md).

## In one sentence

GregTech New Horizons as a standalone game: start on Terra with nothing and climb the tech tiers until your civilization reaches the top of the Kardashev scale.

## Inspirations

| Source | What we take |
| --- | --- |
| GregTech New Horizons (Minecraft modpack) | The whole progression: materials, voltage tiers, machines, multiblocks, ore veins, long recipe chains. Full depth and strictness. |
| Minecraft | Biomes, chunks, survival basics, game modes, `/gamerule`. |
| Cube World | The voxel look. |
| Distant Horizons, Voxy (Minecraft mods) | Terrain visible to the horizon. |

## Pillars

1. **GTNH depth.** Same depth and strictness as GTNH. Every tier is earned. No busywork is removed just to make it shorter.
2. **Built to be modded.** Blocks, items, materials, mobs and worlds are added through frameworks. Adding one is a new definition, never a copy of old code. There is no modding kit yet, but every system is designed as if one is coming.
3. **Fast.** The game uses every CPU core and never freezes while the world generates. Performance is a feature, not a cleanup task.
4. **Looks real.** Voxel shapes, rendered with our own voxel lighting (light levels and shadows through the blocks), Unreal's clouds, sky and shaders.
5. **Solo and multiplayer are the same game.** Solo is a server with one player on it. Every feature is designed for both.

## Progression

The goal is to climb the Kardashev scale, which measures a civilization by how much energy it controls.

| Kardashev type | Meaning | Where it happens |
| --- | --- | --- |
| Type 0 | Below planetary scale | Terra, from the stone age to early electricity |
| Type I | Uses the energy of a whole planet | Terra and the home system |
| Type II | Uses the energy of its star | The home star (Dyson structures) |
| Type III | Uses the energy of a galaxy | Generated star systems |

GregTech's voltage tiers (ULV, LV, MV, HV and up to MAX) sit inside these types. The exact mapping of tiers to types is an open decision.

## The universe

- A fictional universe based on our own, and it never ends.
- The home system is a near copy of the Solar System. **Terra** is its Earth and the world every player spawns in.
- Beyond the home system, star systems and their planets are procedurally generated, without end.
- How players travel between worlds (rockets, gates, or both) is decided later, when we design the space tiers.

## Worlds

- Every world is procedurally generated from a seed.
- Worlds are flat and 150,000 by 150,000 blocks by default. Each world's definition can set its own size and height. Terra is 645 blocks tall, with sea level at 180 and peaks up to about 400 blocks above the sea.
- At the world border the player gets a warning. Staying outside kills them. Terrain past the border is still drawn, so the world looks endless.
- **Terra** has Minecraft-style biomes (forests, deserts, oceans, mountains, caves) and GregTech-style ores: large veins of mixed ores placed on a grid, not single scattered blocks.

## Blocks and voxels

- The world is a grid of **blocks**. A block is 1 m on each side, the same size as in Minecraft.
- Every block type is built from **voxels**: 31 by 31 by 31 per block, so each voxel is about 3.2 cm. The odd number gives every block a center voxel, so pipes and other shapes stay centered.
- Voxels give block types their shape and look. A pipe is thin, a machine has a detailed face, and stone shows fine color detail with real relief. The detail is much finer than Cube World's.
- Players place and break whole blocks. They cannot edit single voxels (we may revisit this once we know the performance).
- Large machines are multiblocks: structures made of several blocks, like in GregTech.

## Players and modes

- Solo, or multiplayer with up to 4 players to start. The limit goes up as testing allows.
- **Survival:** health, hunger, hostile mobs, day and night, death.
- **Creative:** build freely and test anything.
- **Spectator:** fly through blocks and watch, unseen. Spectators cannot change the world, pick up items, or be hurt.
- PvP is allowed.
- `/gamerule` settings tune each world. Examples (not a final list): PvP on or off, keep inventory on death, mob spawning, day and night cycle.
- Only **operators** can change gamerules or switch game modes. In solo you are the operator. On a server, the server's admin list names the operators.

## Open decisions

| Decision | Needed before |
| --- | --- |
| How players travel between worlds (rockets, gates, both) | Designing the space tiers |
| The end goal: is Type III the end, or is there something past it? | Designing the late game |
| How GregTech's voltage tiers map onto the Kardashev types | Designing the progression |
| The SpacetimeDB license for shipping it to players (solo copies included) | Any public release |
