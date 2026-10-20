# Effects

How visual effects work and how to add one. An effect is particles that appear, move, spin, fade and glow, each a small voxel shape built from voxels as big as a block's (a leaf with its stem, a chunk of stone, a puff of smoke, a flame tongue, or a single voxel for a spark): a torch's flame, sparks and smoke, leaves falling from trees, debris where a block breaks, and later what items, spells and attacks show. A new effect is a new file in `definitions/effects/`; a block plays it by naming it. Run the commands from the repository root.

## How it works

- **Only for show.** Effects run in the game only (`crates/effects`, called through the bridge every frame); the server carries the files like every definition but never runs an effect. Each player rolls their own particles, so two players see different sparks. Effects never change the world.
- **Blocks play them.** A block's `effects` lists what it plays: `ambient` effects on and on while the block is within 32 blocks of the camera (a torch's fire, leaves falling), and a `break` effect once where it disappears (broken, or set to air). One effect may be the default for `break` (`"default_for": "break"`): every block that names none plays it, except liquids.
- **Every player sees a break.** The game compares each section's old and new blocks when the server changes it, so a broken block plays its effect for everyone who sees it. A change of more than 8 blocks at once (generating land) plays nothing.
- **Anything can play one once.** `UVoxelEffectsSubsystem::Play(Effect, Location, ColorsOf)` runs an effect's bursts at an exact place (Unreal centimeters, including fractional block positions): the entry point for items, spells and attacks. A fluid's contact and waterfall effects are chosen by its `interactions` (`docs/fluids.md`); water uses expanding voxel rings, droplets and mist, lava uses glowing spray. Fluid ambient sources are restricted to open surfaces.
- **One batch per shape.** The game draws the particles of each shape as one batch (`AVoxelEffectsActor`, material `M_VoxelEffect`): copies of the shape's voxel mesh, with each voxel's color. Each frame the effects write each particle's place, scale, turn, tint, opacity and glow into a small float texture, and the GPU moves its copy there. A batch starts small and doubles when more of its particles live; a batch with none is hidden. At most 1024 particles of one shape live at once (past that, that shape spawns none until some die), so a forest's leaves never crowd out a torch's flames. Solid particles stay sharp and fade by dropping a share of their pixels each frame, so they never need sorting; see-through ones (`opacity` below 1, smoke) are blended instead (`M_VoxelEffectSeeThrough`), soft and faint enough that their order does not show.
- **Wind and ground.** Particles with `drag` drift with the weather's wind at the camera, as much as their `wind` says. Particles that `land` stop when the lowest corner of their turned shape reaches the first solid or liquid block below the block they started in (not plants), then settle flat, turned only about the vertical (a leaf lies on the ground), until they die. That ground is found once, where they start: a leaf blown far lands at the height of the ground it started over (a known limit).
- **Flickering flames.** A block's `light` may `flicker` (0 to 1): the glowing voxels of its model (a torch's flame) dim and brighten in the material (`FLICKER_HLSL` in `Tools/assets/setup_editor_assets.py`: a few sines at a phase from the block's column, so neighbors never flicker in step). The light the block gives stays steady (`docs/lighting.md`).

## The loop

1. Add or change a file in `definitions/effects/`, and name it in a block's `effects`.
2. Check it: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate`.
3. Look at it without the game: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:torch_fire` writes `Saved/Previews/Effects/effect_voxeltech_torch_fire.png`, a strip of 8 frames seen from the side, with a light wind blowing to the right. An effect playing on and on starts after 30 seconds of play, a quarter second between frames, from a block that plays it (a square of up to 5 by 5 for sparse effects such as falling leaves); one playing once starts as it plays, 0.15 seconds between frames. An effect no block plays (an item's or a spell's) plays from a bare spot, in grey where it takes the block's colors. Each particle is drawn voxel by voxel, turned as in the game; glowing ones are drawn brighter, as the game's bloom would.
4. Publish, run `spacetime call --server local voxeltech sync_content`, rebuild the game, and look at it:
   - Ambient effects: place their block with `/setblock` (operators) in a capture, for example `powershell -File Tools\playtest_capture.ps1 -Name torch -Chat "/setblock 67 271 64 torch" -Options "-VoxelPlaytestTime=00:00 -VoxelPlaytestView=behind -VoxelPlaytestLook=-35"`, and send the same line with `air` afterwards. Use absolute coordinates in captures (AGENTS.md says why).
   - Effects playing once: `-VoxelPlaytestEffect=voxeltech:block_debris` plays one on the ground 8 blocks in front of the camera, in the ground's colors, just before the screenshot. In a running game, the console command `voxel.Effects.Play voxeltech:block_debris` does the same.
   - `log LogVoxelEffects Verbose` (in `-Commands`) logs every block break that plays an effect.
   - `voxel.Effects.Draw 0` (in `-Commands`) hides every particle and spawns none, to compare a scene or its frame time without effects.

## The file (`definitions/effects/`)

```json
{
  "id": "voxeltech:block_debris",
  "name": "Block Debris",
  "default_for": "break",
  "emitters": [
    { "burst": 12, "lifetime": [0.7, 1.3], "velocity": { "min": [-1.6, 1.2, -1.6], "max": [1.6, 3.4, 1.6] },
      "gravity": 16, "spin": 540, "size": [1, 0.8], "colors": "block", "fade": 0.3, "lands": true,
      "shapes": [
        { "size": [2, 2, 2], "colors": { "chip": "#ffffff", "chip_dark": "#b4b4b4" },
          "steps": [
            { "box": { "from": [0, 0, 0], "to": [1, 1, 1], "color": "chip" } },
            { "noise": { "colors": ["chip", "chip_dark"], "scale": 1, "seed": 32 } }
          ] }
      ] }
  ]
}
```

| Field | Meaning |
| --- | --- |
| `id`, `name` | As for every definition. |
| `default_for` | Optional: `"break"` makes it the effect every block without its own `break` plays (not liquids). At most one effect per trigger; it must play once. |
| `emitters` | 1 to 8 emitters that play together. Either every emitter has `per_second` (the effect plays on and on) or every one has `burst` (it plays once). |

Places are in the block's voxels (0 to 30, like model boxes); speeds in blocks per second; y is up.

| Emitter field | Meaning |
| --- | --- |
| `per_second` | A steady stream: particles per second from each block playing it. Fractions are fine (`0.02` is one every 50 seconds). |
| `burst` | All at once: 1 to 256 particles each time it plays. |
| `from`, `to` | Optional: the box (inclusive voxels) particles appear in; the whole block by default. |
| `lifetime` | `[shortest, longest]` seconds a particle lives, above 0 and at most 60. |
| `velocity` | Optional: `{ "min": [x, y, z], "max": [x, y, z] }`, the slowest and fastest starting speed on each axis, picked at random; still by default. |
| `gravity` | Pull down in blocks per second squared; below 0 the particle rises (smoke, heat). Default 0. |
| `drag` | Share of its speed a particle loses per second, toward the wind's speed: with drag, the wind carries it. Default 0. |
| `wind` | 0 to 1: how much of the wind it drifts with (needs `drag`). Default 0. |
| `flutter` | Blocks it swings from side to side as it moves, like a falling leaf. Default 0. |
| `spin` | Fastest tumble, degrees per second, about a random axis. Default 0. |
| `shapes` | Optional: 1 to 4 shapes, one picked at random per particle. Each is a small voxel model written like a block's model: `size` (1 to 15 voxels a side, x, y up, z), `colors` and `steps` ([blocks.md](blocks.md#steps)); its voxels are as big as a block's. Without `shapes`, a particle is a single voxel (a spark). A shape that does not spin stands upright. |
| `size` | `[at birth, at death]`: how big each voxel of the shape is, in block voxels (1 keeps a block's voxel size), changing evenly over its life. A single-voxel particle of size 4 is a cube 4 voxels wide. |
| `response` | Optional source-influence gains: `{ "rate": 6, "size": 3, "velocity": 2 }`. Each defaults to 1. Maximum gains are rate 1 to 16, size 1 to 8 and velocity 1 to 4. At influence `i` (0 to 1), a multiplier is `1 + (gain - 1) * i`. Rate scales steady emission and burst counts; velocity scales birth speed; size applies for the particle's whole life, including landing bounds. Generic sources have influence 0. Fluids supply their local bulk and impact influence ([fluids.md](fluids.md#appearance-and-interactions)). |
| `colors` | A list of `#rrggbb` colors, one picked per particle, or `"block"`: the most common colors of the block playing it (each leaves variant falls in its own colors; debris takes the broken block's). The pick tints the shape: each voxel's color is multiplied by it, so shapes meant to be tinted are painted in white and greys. Leave `colors` out to keep the shapes' own colors (a flame tongue); only an emitter with `shapes` may. |
| `fade_to` | Optional: the color its tint turns to by its death (from white when it keeps its own colors). |
| `opacity` | Above 0 to 1 (default 1). Below 1 the particle is see-through (smoke) and drawn blended rather than solid. |
| `fade` | Seconds before its death over which it fades out. Default 0 (it vanishes). |
| `glow` | How brightly it shines by itself, like a block's glowing voxels (a torch's flame licks are 1.6, its sparks 6). Default 0: lit by the world only. |
| `lands` | Stops on the ground below it and lies there until it dies. Default false. |
| `needs_air_below` | Plays only from blocks with air right below them (leaves fall from the underside of a tree). Default false. |

Response changes each source, never the shared emitter definition. Replacing a source column preserves emission timing for unchanged emitter/block pairs. Bursts remain capped at 1,024 spawn attempts per emitter, and the live particle cap remains 1,024 per shape. Translucent particles fade against opaque scene depth over one block, in addition to their lifetime fade.

## In a block file

```json
"light": { "level": 14, "color": "#ffb565", "glow": ["flame_core", "flame"], "flicker": 0.18 },
"effects": { "ambient": ["voxeltech:torch_fire"], "break": "voxeltech:block_debris" }
```

| Field | Meaning |
| --- | --- |
| `effects.ambient` | Effects that play on and on while the block is near the camera. Each must play on and on (`per_second`). They turn with the way the block faces, and on a wall move by its `placement.wall.shift`, so a wall torch's flame stays at its tip (see [blocks.md](blocks.md#placement)). |
| `effects.break` | Optional: the effect that plays once where the block disappears, instead of the default for breaking. It must play once (`burst`). |
| `light.flicker` | Optional, 0 by default: how much its glowing voxels flicker, from 0 (steady) to 1 (dips to dark). See [blocks.md](blocks.md#light). |

## Growing it

- **A new trigger** (placing a block, a step on it) is a new `Trigger` variant (and its place in `Trigger::ALL`) in `crates/content/src/effects/effect.rs`, the same number in `VT_TRIGGER_*` (`voxeltech_bridge.h`) and `EVoxelEffectTrigger` (with its `static_assert` in `VoxelEffectsCore.cpp`), and the game code that calls `FVoxelEffectsCore::Trigger` at that moment. Block files then name it like `break` (`"place": "voxeltech:..."`), and an effect can be its default.
- **A new way to move** (homing on a target, orbiting, a trail) is new emitter fields with their checks (`crates/content/src/effects/emitter.rs`) and the motion in `crates/effects/src/particle.rs`; the preview and the game draw it with no other change.
- **A new shape** is only data: a new entry in an emitter's `shapes`. Each shape adds one batch and 1024 particles of room (an emitter without shapes has its own single voxel).
- **Items, spells and attacks** play an effect where they happen through `UVoxelEffectsSubsystem::Play`. An effect that follows a moving thing (a spell in flight) needs a handle to move it, which does not exist yet.
