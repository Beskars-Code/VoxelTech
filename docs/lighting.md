# Lighting

How the land is lit, who owns each number, and how to look at it. Run the commands from the repository root.

## How it works

- **Unreal does not light the land.** Unreal's own lights only light the sky. `Config/DefaultEngine.ini` turns off Lumen, hardware ray tracing, distance fields and virtual shadow maps, and sets reflections to screen space. Torches have no Unreal point light. The sky light has intensity 0 and no real-time capture. The sun and the moon are directional lights with diffuse and specular scale 0 that cast no shadows. Runtime meshes have no distance fields and Unreal cannot build Nanite for them, so Lumen needed hardware ray tracing to see the terrain at all, and a frame took about 1.6 times as long as with the voxel lighting at Epic (see What it costs).
- **What Unreal still does.** The sky atmosphere (the sun and the moon are its two lights), the height fog with its glow toward the sun (no volumetric fog), the sun's light shafts (light shaft bloom with occlusion, the god rays), bloom, exposure, contrast and saturation (the post process `Grade` in `AVoxelSkyActor`), screen-space reflections and the upscaler. The water draws its own color, unlit (`docs/architecture.md`, Liquids). Rain, snow and lightning light themselves; a lightning bolt still has one unshadowed Unreal point light for its flash. The sun and moons, stars, aurora and clouds are not Unreal's: the voxel sky pass draws them from the same light numbers (`docs/sky.md`, What the sky draws).
- **A block says how it takes light.** The bridge hands the game one entry per palette number (`vt_terrain_light_blocks`, `crates/bridge/src/light.rs`, worked out in `crates/mesher/src/light.rs` from the block's `opaque`, `liquid`, `light` and the voxels of its model): its kind, its filter, the light it gives, whether it stops the sky's column, and a coarse picture of its shape. `blocktool light-blocks` prints the table. No code names a block.

| Entry | Meaning |
| --- | --- |
| kind | `0` clear (air, liquids, a number with no block): light and the sun pass. `1` full cube: an opaque block stops everything. `2` partial: the sun is traced through its shape (leaves, plants, torches). |
| filter | Extra light levels lost entering the cell. `0` air and plants, `1` leaves and other see-through blocks, `2` water, `15` opaque blocks and lava (nothing enters). |
| emit | Block light given, 0 to 15 for red, green and blue: the block's `light.level` scaled by each channel of `light.color`. A level 14 `#ffb565` gives 14, 10 and 6. |
| stops sky column | Whether sky light falling straight down stops here: opaque blocks, leaves and liquids. |
| shape | 8 by 8 by 8 cells over the block. Opaque and see-through blocks set a cell when half its voxels are solid, so leaves keep the gaps that make dappled light. Plants and torches set a cell when an eighth is, so a thin stem still casts a thin shadow. |

- **The window.** `FVoxelLightWorld` (`Source/VoxelLightRendering/`) keeps a copy of the blocks on the GPU: 17 by 17 by 17 sections of 15 blocks (255 blocks a side) centered on the camera's section, wrapped, so a block lives at its coordinates modulo 255 and moving the camera rewrites only the slots that changed. Beside it is a heightmap of column tops, 68 by 68 chunk columns (1020 blocks a side): for each block column, its sky top (just above its highest block that stops sky light falling straight down) and its ground (just above its highest solid block that is not see-through), so the far fallback knows a canopy from rock. Both are worked out with the column surfaces, where the terrain builds them (`FVoxelColumnSurface`, on the generation worker, and again from the stored sections when a player edits the column).
- **The feed.** `UVoxelLightingSubsystem` (`Source/VoxelTech/*/Lighting/`) sends the palette table when the terrain core is ready, then reads the loaded sections (`UVoxelTerrainSubsystem::FindSection`) and the column surfaces (`FindColumnSurfaces`; columns players edited keep none and are scanned with `SampleColumn`) into the window, up to 256 sections and 256 columns a frame, nearest first. A changed column (`OnColumnsChanged`) is read again; an empty rectangle means a new map and everything is read again. It also gathers the creature parts near the camera as shadow casters, and receives the sky's light.
- **Light levels.** As in Minecraft: sky light 0 to 15, and block light 0 to 15 for each of red, green and blue. A cell takes the strongest of its own light and its six neighbors' minus one level, minus its block's filter. Its own light is the block's `emit`, and full sky light when the sky shines straight down on it (above its column's sky top). Opaque cubes let nothing through. So a light of level L reaches L - 1 blocks, a cave mouth darkens block by block, a canopy is shaded because leaves stop the straight-down sky and filter the sideways light, and a warm light turns redder toward its edge (blue runs out first, then green). `VoxelLightPropagate.usf` runs in the slots (sections) that changed: one pass sets each cell to its own light, then 15 passes each carry the light one level farther. A slot whose blocks changed is reset and spread together with the 26 slots around it, in one batch: its old light reached at most 14 blocks, so all of it lies in those 27 and the slots beyond are fair borders, and the light ends the same whatever order changes arrive in. At most `voxel.Light.SpreadBudget` slots spread a frame (a group of 27 is never split), nearest the camera first; a teleport fills the whole window in a few seconds. Light levels hold out to 105 blocks from the camera on each axis and fade to the far fallback by 120, so the edge moves with the camera instead of jumping a section at a time; slots next to sections that left the window are worked out again.
- **Shadows.** `VoxelLightShadow.usf` traces the sun's or the night's light for each visible point, at half resolution blended up along depth (`voxel.Light.ShadowHalfRes`). `voxel.Light.ShadowRays` rays (2) go toward random points of the light's disc, so the width of the light (`voxel.Sky.SunRadius`, 1.5 degrees for the sun, up to 20 for a moonless night) is the softness; the upscaler averages the noise over frames. A ray walks the window a block at a time. A full cube stops it. A partial block traces its 8 by 8 by 8 shape. A column the ray is already above is skipped. Past the window the ray walks the sky-top heightmap (a column shades a ray passing below its top), out to 384 blocks. Last, each ray looks once where it crosses the middle of the blocky cloud layer (see Cloud shade below). Creature parts shade too: `UVoxelLightingSubsystem` gathers the parts of every body within 48 blocks of the camera (hidden ones too, up to 1024, nearest first) as boxes, `VoxelLightCasters.usf` lists them in a camera-centered grid of 24 by 24 by 24 cells of 4 blocks, and a ray tests the boxes in the cells it crosses.
- **The lighting pass.** `FVoxelLightExtension` runs one full-screen pass after Unreal's base pass (`PostRenderBasePassDeferred`), and `FVoxelLightScene::Prepare` does the uploads and light spreading before the views. For every opaque surface in the G-buffer it adds to scene color: ambient light, the diffuse color over pi times the sky's ambient color times the brightness of the sky light level, plus each block light color times the brightness of its level, times the surface's ambient occlusion; and direct light, (Lambert plus GGX) times the cosine to the light times the light's color times the traced shadow, plus the back-light that foliage and thin materials let through. Face corners are shaded as in Minecraft's smooth lighting (see Corner shading below). Light levels are read half a block off the surface along its normal and blended between the eight nearest cells. Brightness is Minecraft's curve, `share / (4 - 3 * share)` for a share of level / 15, so it falls fast below the top levels. Unlit surfaces (water, sky) are skipped, and so are scene and reflection captures.
- **Far terrain** is lit by the same pass. Past the light levels (the far fallback) a column alone gives sky light 15 above its sky top (open sky where nothing is loaded), 11 between its sky top and its ground (under a canopy) and 0 below its ground (under rock), and block light is zero. A cell also looks up to 5 columns sideways along x and z (`FALLBACK_REACH`; `ColumnSkyLevel` and `FallbackSkyLevel` in `VoxelLightCommon.ush`) for a column open to the sky at its height, taking one level less per column, as spread light would, so the faces of leaning cliffs and butte walls and the faces under far ledges are not pure black at night and in shade; air deeper in stays dark (far caves). Its materials also darken by the sky light baked in front of each cell (`docs/architecture.md`). Far water draws its own color from `MPC_Light`. Far land shades it too, through the far tops (below).
- **The far tops.** `FVoxelLightFarTops` (`Source/VoxelLightRendering/Private/FarTops/`) keeps the tops of the far land far terrain draws, out to 16 km: 5 wrapped maps of 512 by 512 texels around the camera, a texel 4 blocks wide at level 0 and twice as wide at each level above (level 0 reaches 1 km out, level 4 16 km), stacked in one texture. A texel holds just above the highest land in it, from the finest far tile drawn there. The far terrain hands each tile's 30 by 30 cell tops (taken from its faces looking up when it arrives, `FVoxelHorizonTiles`) and where what it draws changed; the maps follow the camera a page of 32 by 32 texels at a time and read changed pages again, nearest first, about 1 ms of game thread a frame at most while far terrain refines (none once it has). Each texel carries its page's tag, so the shaders never read a page the GPU has not received yet; a new map clears the texture first, so no page of the old map's passes as current. Far terrain is drawn bent around the planet (`docs/architecture.md`, A planet's curve), so the shaders raise each far surface back (`Unbent`) before they compare it with the tops.
- **Far shadows.** One ray toward the light's center walks the far tops out to 6 km (`TraceFarTops` in `VoxelLightShadow.usf`), a texel at a time, coarser the farther it has gone (a texel per 16 blocks gone at least, so it reaches 6 km in under 256 steps), so mountains cast long shadows across far valleys at sunset and far trees shade the ground beside them, and near land is shaded by far land too. Far tops are empty where near terrain draws, so a near point is never shaded by its own land through them; the walk starts where its ray can first leave near terrain's disc around the camera, and loaded columns' sky tops count where the walk over the column tops did not look (past 384 blocks, or from the start for a point past their window). A point skips its own texel. `voxel.Light.FarShadows` (1) turns them on.
- **Far shade.** On far terrain, far land around a point hides part of its sky (`FarSkyOpen` in `VoxelLightComposite.usf`): in 8 directions, at two reaches that grow with the point's distance (1.5% of it, 12 to 192 blocks, and three times that), the steepest rise of the land above it takes up to `voxel.Light.FarShade` (0.6) of its sky light, so valleys, canyons and the feet of cliffs read deeper, as screen-space ambient occlusion does for Distant Horizons. It fades in where the light levels fade out.
- **Who owns the light.** `AVoxelSkyActor` is the one owner of the numbers (`docs/sky.md`). Each frame `HandLight` builds the `FVoxelLightParams` and gives them to `UVoxelLightingSubsystem`: the direction and color of the light that casts shadows (the sun's light through the air with extra golden-hour warmth, or, once the sun is just below the horizon, the night's light), the width of that light, the open sky's ambient color (blue white by day, peach and lavender at golden hour, purple at dusk, deep blue at night, by the sun's height) times its brightness, and block light's brightness at level 15, and the blocky clouds (`FVoxelLightParams::Clouds`), which the sky pass draws and the shadow pass shades the ground with. `ShareLight` writes `TowardLight`, `LightColor` and `SkyAmbient`, and `SkyShare` (1 in the open, down to 0 under rock, from `UVoxelSkySubsystem::GetUnderRock`), into the parameter collection `Content/Lighting/MPC_Light` (made by `Tools/assets/setup_lighting_assets.py`) for the water, which scales the sun's and the sky's light and its reflection of the sky by `SkyShare`, so water in a cave takes no daylight. `TintSky` tints the sky atmosphere's own luminance toward pink and lavender at golden hour (`voxel.Sky.GoldenSky`), so the sky does not stay blue while the land turns gold. The weather passes the sky how dark storms make it and when lightning flashes, and the sky dims and flashes the light with it.

## Corner shading

Minecraft's smooth lighting: a face is darker in a corner. For each face of a block (along an axis, with a full cube or leaves in the cell behind it: not plants or creatures) the lighting pass (`CornerOpen` in `VoxelLightComposite.usf`) works out how open it is. It checks the 8 cells around the face in the layer the face looks into; full cubes and leaves (partial blocks that stop the sky column) close corners. A corner closes a third for each block beside it (both edge blocks close it fully), blended over the face. A closed corner keeps `voxel.Light.CornerShade` (0.35) of the sky and block light and `voxel.Light.CornerShadeSun` (0.7) of the sun's or the moon's light; 1 turns each off. It needs the blocks, so it fades out with the spread levels. `voxel.Light.Debug 6` shows how open the corners are.

## Cloud shade

The blocky clouds shade the ground. Each shadow ray looks once where it crosses the middle of the cloud layer (`CloudShade` in `VoxelLightShadow.usf`), and a cloud there takes `voxel.Light.CloudShade` (0.65) of the light (0 makes clouds cast no shade). The ray reads the same pure cloud function as the sky pass (`Shaders/Private/VoxelSkyCloudField.ush`), from the cloud numbers the sky hands the lighting (`FVoxelLightParams::Clouds`, an `FVoxelSkyClouds`), so the shade sits under the clouds in the sky. `VoxelLightRendering` depends on `VoxelSkyRendering` for that struct.

## Where each job lives

| Job | Where |
| --- | --- |
| What each block gives and stops | `crates/mesher/src/light.rs`, `crates/bridge/src/light.rs`, `blocktool light-blocks`; a block's `opaque`, `light` and model in `definitions/blocks/` (`docs/blocks.md`) |
| Feeding blocks, sky tops and creature casters | `Source/VoxelTech/*/Lighting/` (`UVoxelLightingSubsystem`) |
| The GPU copy, spreading, shadows and the lighting pass | `Source/VoxelLightRendering/` (`FVoxelLightWorld` on the game thread, `Render/VoxelLightScene.*` and `Render/VoxelLightExtension.*` on the render thread) and `Shaders/Private/VoxelLight*.usf` and `.ush` |
| The light's numbers, exposure and grade | `AVoxelSkyActor` (`HandLight`, `ShareLight`, `LightUp`) |
| The sun, moons, stars, aurora and clouds | `Source/VoxelSkyRendering/` (`FVoxelSkyPass`) and `Shaders/Private/VoxelSky*`, fed by `FVoxelSkyDrawing` (`docs/sky.md`) |
| Haze toward the sun | `UVoxelFogAndCloudsComponent` (`docs/weather.md`) |
| The water's light | `MPC_Light`, `Tools/assets/shaders/water.hlsl` and `water_screen.hlsl` |
| Engine settings | `Config/DefaultEngine.ini` |

## Console variables

All of them apply at once. Pass them to a capture with `-Commands`. The Shadows row of the settings screen is Unreal's shadow quality group, so it changes the two shadow variables at its level; a capture runs at Epic unless it says `scalability 1` (Medium), so its shadows trace 2 rays at full resolution. What the sky draws has its own variables (`voxel.Sky.Draw`, `.SunSize`, `.MoonSize`, `.Stars`, `.Aurora`, `.CloudHeight`, `.ClearClouds`), listed in `docs/sky.md`.

| Variable | Default | Meaning |
| --- | --- | --- |
| `voxel.Light.Enable` | 1 | 0 skips the lighting pass, so surfaces show only their own glow. For debugging. |
| `voxel.Light.ShadowRays` | 2 | Shadow rays per point (1 to 8), spread over the light's disc. The Shadows setting sets it (`Config/DefaultScalability.ini`): Low 1, Medium 2, High 3 (all at half resolution), Epic 2 and Cinematic 4 (at full resolution). |
| `voxel.Light.ShadowHalfRes` | 1 | 1 traces shadows at half resolution; 0 traces every pixel. The Shadows setting sets it: 1 from Low to High, 0 for Epic and Cinematic. |
| `voxel.Light.SpreadBudget` | 216 | Slots (sections of the window) whose light spreads again per frame at most, nearest first; a changed slot spreads with its 26 neighbors, a group that is never split. |
| `voxel.Light.Debug` | 0 | Shows instead of the lit scene: 1 the traced shadow, 2 sky light level, 3 block light levels, 4 ambient light only, 5 direct light only, 6 how open the face corners are. |
| `voxel.Light.CornerShade` | 0.35 | What a closed face corner keeps of the sky and block light; 1 turns corner shading off. |
| `voxel.Light.CornerShadeSun` | 0.7 | What a closed face corner keeps of the sun's or the moon's light. |
| `voxel.Light.FarShadows` | 1 | 1 lets far land cast the sun's and moon's shadows past the column tops, out to 6 km; 0 stops shadows at 384 blocks. |
| `voxel.Light.FarShade` | 0.6 | How much far land around a far point can take of its sky light (valleys, canyons, the foot of cliffs); 0 turns it off. |
| `voxel.Light.CloudShade` | 0.65 | How much of the sun's or the moon's light a cloud takes where a shadow ray crosses the cloud layer (0: clouds cast no shade). |
| `voxel.Sky.Ambient` | 0.2 | The open sky's light on a surface under full sky light, as a share of the sun's. How bright shade is. |
| `voxel.Sky.BlockLight` | 1.2 | Block light at level 15 (beside a torch), as a share of the sun's light. |
| `voxel.Sky.SunRadius` | 1.5 | How wide the sun is seen for its shadows (half its angle, degrees). |
| `voxel.Sky.GodRays` | 0.7 | How bright the sun's light shafts are over the sky behind trees and hills. |
| `voxel.Sky.GoldenWarmth` | 0.85 | How much warmer the sun's light turns low in the sky than the air alone makes it, 0 to 1. |
| `voxel.Sky.GoldenExposure` | 0.6 | Exposure added (stops) while the sun is low, so the sky around it stays bright. |
| `voxel.Sky.GoldenSky` | 0.8 | How pink the sky itself turns at golden hour, 0 to 1: the atmosphere's sky luminance is tinted toward (1, 0.82, 0.88) by it. |
| `voxel.Sky.Bloom` | 1.1 | Bloom intensity. |
| `voxel.Sky.Contrast` | 1.08 | The picture's contrast (1 leaves it). |
| `voxel.Sky.Saturation` | 1 | Color saturation in fair daylight (storms dull it; at night it is times 0.6 and the colors turn cooler). |
| `voxel.Sky.NightExposure` | -1 | Exposure change (stops) on the darkest night. |
| `voxel.Sky.NightSkyLight` | 8 | The open sky's ambient light at night, times the night's light. |
| `voxel.Sky.NightLight` | 0.012 | The night's light from high above, as a share of the sun's. |
| `voxel.Weather.SunHaze` | 2 | How brightly the haze glows toward the sun, in the sun's color through the air (0 turns it off). |
| `voxel.Weather.SunHazeTightness` | 8 | How tightly that glow gathers around the sun. |
| `voxel.Weather.ClearFogShare` | 0.4 | Where light weather's fog starts, as a share of the way to the far terrain's reach (0 starts it at the camera). Clear air's haze (`docs/sky.md`, Haze) builds up from the camera. |

## Looking at it

- **The debug views.** `-Commands "voxel.Light.Debug 1"` in a capture shows the traced shadow; 2 the sky light level, 3 the block light levels, 4 the ambient light alone, 5 the direct light alone, 6 how open the face corners are. Use them to tell which part is wrong before touching a number. If far land reads black at night or in shade, compare `voxel.Light.Debug 2` (sky level) on a far butte at night: far air under an overhang used to read 0, and now shows light up to 5 columns in from open sky. The log says `Light: spread N slots in the last second, at most M in a frame; K waiting` (`LogVoxelLight`) while light spreads.
- **A block's table row.** `cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- light-blocks` prints each variant's kind, filter, emitted light, whether it stops the sky column and how many of its 512 shape cells are set. A torch reads `kind 2 filter 0 emit 14, 10, 6 stops_sky 0`; a lamp `kind 1 filter 15 emit 15, 12, 8 stops_sky 1`.
- **The look capture.** One run takes every view, with no HUD or screens (`-VoxelPlaytestNoScreens`) so pictures compare. The coast and the taiga spots were chosen in the world whose seed was 12642705624428453492 (`/seed` tells yours; on another seed find a coast and a taiga with `worldview --find`). The run sends the player to the coast, so it ends by sending them back to the world's spawn (the `restore` shot: the playtest log's `Moving to spawn: /tp me ...` line, or `worldview --find`, says where it is; `128.5 186 -447.5` for that seed) and putting survival back:

```powershell
powershell -File Tools\playtest_capture.ps1 -Name look -Settle 15 -Options "-VoxelPlaytestNoScreens" `
    -Chat "/gamemode creative|/weather clear 60" -Shots ("taiga_dawn 04:40 3945,183,3105,10,5 /tp me 3995 188 3145;" +
    "taiga_day 13:00 3945,184,3105,38,0;" +
    "coast_dawn 04:40 1850,183,1100,-15,4 /tp me 1925 187 1100;" +
    "coast_noon 14:30 1850,183,1100,0,2;" +
    "coast_eve 19:20 1850,183,1100,0,3;" +
    "sunset_sea 19:45 1880,185,1100,170,4;" +
    "land_golden 19:15 1905,196,1100,0,-12;" +
    "coast_night 23:30 1850,184,1100,0,8;" +
    "restore 12:00 - /tp me 128.5 186 -447.5|/gamemode survival|/weather auto")
```

  The screenshots land in `Saved\Screenshots\Captures\look\look_<shot>.png`. Take the same run before and after a change (`-Name look_before`, `-Name look_after`), then set them side by side. Golden hour (19:15 to 19:45) and dawn (04:40) show the sky's colors and the sun's warmth, and `coast_night` shows the night values.
- **Side by side.** `powershell -File Tools\diagnostics\contact_sheet.ps1 -Images a.png,b.png -Output Saved\Screenshots\sheet.png -Columns 2 -Width 960` puts screenshots in one smaller picture with their names, to compare looks or hold them against reference pictures. `-Crop "x,y,w,h"` (pixels of the originals) shows only that part of each, to compare small details at full size.

## What it costs

Measured on 2026-10-20 at the fixed spawn view, 1080p, RTX 5080, far terrain off (`-Commands "voxel.Horizon 0"`) in both, the commit before this change against this one, captured one after the other. Each run grows the far terrain's disk cache and slows the next, so frame rates with far terrain on only compare at a matched cache. In these runs Epic traced 3 shadow rays at full resolution; it now traces 2 (the Shadows setting), which costs less.

| | Before (Lumen with hardware ray tracing) | Now |
| --- | --- | --- |
| Epic | 121 fps, GPU 4.85 ms, render thread 8.23 ms | 195 fps, GPU 3.95 ms, render thread 5.13 ms |
| Medium (`scalability 1`) | 147 fps, GPU 4.24 ms, render thread 6.75 ms | 190 fps, GPU 3.31 ms, render thread 5.26 ms |

The worst case is a forest with the sun low, where long shadow rays cross many leaf blocks: at 1905, 196, 1100 at 19:00, far terrain off, Epic, the old lighting ran 54 fps (GPU 7.75 ms, render thread 18.65 ms) and the voxel lighting 123 fps (GPU 7.58 ms, render thread 8.14 ms) with 2 rays at full resolution. There the shadow pass is the largest of ours: 2.7 ms at 2 rays, 4.0 ms at 3 (why Epic traces 2), and about a quarter of that at half resolution (Medium and High).

Our own passes cost about 0.12 ms of GPU (`VoxelLight`: shadows and the lighting pass; 0.089 ms before corner shading, see below), plus 0.2 to 0.4 ms while light spreads after a change or a teleport, and about 0.05 ms of game thread. Far terrain's game thread cost once fell here too: its tick took 15 to 27 ms a frame while it wanted tens of thousands of tiles (`docs/architecture.md`, One rule picks the tiles); it is about 1 ms now that it wants a few thousand.

The voxel sky pass and corner shading were measured on 2026-10-20 at the spawn of the world with seed 15548066718836185462, 1080p, RTX 5080, Medium (`scalability 1`), far terrain off (`voxel.Horizon 0`), two runs of each, alternating, `main` (before) against the commit that added them (after):

| | Before | After |
| --- | --- | --- |
| Frame rate | 171 and 157 fps | 146 and 156 fps |
| GPU | 3.29 and 3.12 ms | 2.55 and 2.51 ms |

The second pair of runs is bound by the render thread at about 5.9 ms on both sides (the first run after had a game thread spike of 5.24 ms), so the frame rate hardly moved while the GPU time fell. In the second pair, the passes: `VoxelSky` 0.185 ms where Unreal's `VolumetricCloud` took 0.831 ms, and `VoxelLight` 0.120 ms against 0.089 ms (the cost of corner shading).

Far shadows and far shade were measured on 2026-10-26 at the same world, 1080p, RTX 5080, Medium, from a camera 430 blocks up over spawn looking south over far land at 18:30 (a low sun, their worst case), far terrain fully built, three runs alternating: off (`voxel.Light.FarShadows 0`, `voxel.Light.FarShade 0`) 376 fps, GPU 2.13 ms; on 357 and 364 fps, GPU 2.24 ms both. At the player's view at spawn, also 18:30, GPU 3.30 ms with and without them. So they cost about 0.1 ms of GPU at worst, and the far tops about 1 ms of game thread a frame only while far terrain refines.

How to measure it: the fixed spawn view at 1080p with `Tools\playtest_capture.ps1`, both versions (the commit before this change, and this one) captured with `-Commands "voxel.Horizon 0"` so no far terrain differs, at Epic and at Medium. Read the frame rate, GPU time and render thread time from the capture's summary, and the cost of our passes (`VoxelLight.Spread` and `VoxelLight`) with `python Tools\diagnostics\read_gpu_profile.py Saved\Logs\<log> 0.25`.

## Known gaps

- Shapes ignore the block's facing: a wall torch casts its upright shape.
- Items lying in the world cast no shadow.
- A creature part casts its whole box, not its voxels.
- The table is by palette number, so every cell of a block that takes several cells (a tall torch) gives the same light and casts the same shape.
- Water ignores tree shadows on its glint and block light on its color. Under water the surface face is not drawn.
- The water's `SkyShare` follows where the camera is, not the water: a lake seen from inside a cave goes dark, and water in a cave seen from outside it stays lit.
- Torch smoke and other lit see-through effects are lit by Unreal's sun, which casts no shadows now, so smoke in a cave at noon is sunlit.
- Far sky light under overhangs is a guess from the columns around: far away, light can reach air behind a wall up to 5 blocks thick.
- Far shadows follow the light's center only (no soft edge) and stop 6 km along the ray; the far tops of a coarse level take the highest of a few cells per texel, so a thin far spire may cast none.
- Far terrain draws nothing where near terrain covers it, so the far tops are empty there: far shade does not reach between 120 and 384 blocks (corner shading has faded out, the light levels still shade), and a far ray crossing near land reads its column tops, one column per far texel.
- The look panel's debug light line (`ReadLight`) is still an estimate: the strongest source's level minus its distance in blocks, ignoring walls. `voxel.Light.Debug 2` and `3` show the real levels.
- Torch light no longer flickers. Only the flame model does (`flicker`, `docs/blocks.md`).
