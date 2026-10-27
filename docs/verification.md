# Verification

The checks a finished change must pass, in this order. Commands run in PowerShell from the repository root and assume the local server is running (`spacetime start`, see HOWTOSTART.md) and the Unreal Editor is closed. Report each check as verified, failed or inconclusive, with the command and its key output lines.

There are no automated test suites yet (the owner has not asked for tests). `cargo test` must still compile and report 0 failures.

## 1. Rust builds

```powershell
cargo test --manifest-path crates/Cargo.toml
cargo build --manifest-path crates/Cargo.toml --workspace   # 0 warnings
cargo clippy --manifest-path crates/Cargo.toml --workspace  # report warnings, do not hide them
cd spacetimedb; cargo test; cd ..
spacetime build                                              # the server module
```

## 2. Definitions (Rule 8)

```powershell
cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate
cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:log/birch   # then look at the PNG
```

Break a copy, never `definitions/` itself: copy `definitions/` to a temp folder, break one file (an unknown color, a feature pointing at a missing variant), and run `blocktool --definitions <temp> validate`. It must fail with the file name and the reason. Save test files without a byte order mark when checking anything other than that case.

## 3. Server authority (Rule 1)

Never try these on the real database. Publish the module to a disposable one, run the script, then delete it:

```powershell
spacetime publish --no-config --server local -p spacetimedb voxeltech-bench-<name> --yes
python -I Tools\diagnostics\worldgen_validate.py --database voxeltech-bench-<name> --output Saved\Diagnostics\worldgen_validate.json
spacetime delete --no-config --server local voxeltech-bench-<name> --yes
```

The script calls `submit_columns` (the only way generated land is written) and checks 10 things, each refused with its own message and leaving the stored land as it was:

- only the server owner can write;
- another seed's land (an old map's) is refused;
- a block number above the palette's highest is refused;
- a section of the wrong length is refused;
- damaged packing is refused;
- one refused section rolls back the whole call, including the columns before it;
- a column outside the world is refused;
- more than 64 columns in one call are refused;
- editing a block in a generated section copies the packed section into `section` (an edited row) and removes the packed one;
- generation never replaces an edited section.

While a `/newworld` is still removing the old map (`SELECT * FROM new_map` shows `clearing` true), a call with the world's seed is refused too. The script does not test that: check it by hand in the game.

### Converting an old save

Sections saved before packing live unpacked in `section`. `sync_content` starts the one-time `pack_old_sections` timer, which moves them into `generated_section` and logs `every generated section is packed` when done (`spacetime logs --server local voxeltech`). Afterwards `SELECT COUNT(*) AS unpacked FROM section WHERE edited = false` must be 0.

## 4. Repeatable generation (Rules 4 and 7)

Run `worldgen` twice and compare the generated land and the palette after each run. Generated land is the private `generated_section` table (only the server owner can read it, which `spacetime sql` does as the CLI's login; the packed bytes come back as a hex string). Edited sections stay in `section`:

```powershell
cargo run -q --release --manifest-path crates/Cargo.toml -p worldgen
spacetime sql --server local voxeltech --format json "SELECT chunk_x, chunk_z, level, packed, parts FROM generated_section"
spacetime sql --server local voxeltech --format json "SELECT chunk_x, chunk_z, level, blocks, parts FROM section WHERE edited = true"
spacetime sql --server local voxeltech "SELECT * FROM block_palette"
```

The rows of both runs must be identical (ignore the timing field), the palette numbers unchanged, and the section IDs unchanged (sections are updated in place). A real world has millions of rows: add a `WHERE world_id = 1 AND chunk_x BETWEEN ...` filter, or hash the rows with `Tools/snapshot_sections.ps1` instead.

## 5. Unreal

Build the editor target (see AGENTS.md); it must succeed with no warnings from `Source/VoxelTech`. A no-op build shows no compiler output, so touch the `.cpp` files' dates (not their contents) when you need to see the compiler.

Run the playtest check from AGENTS.md (`-VoxelPlaytest`) and wait for it to quit by itself. From `Saved/Logs/Playtest.log`:

- `Terrain ready: ... sections in ... chunk columns` and `Arrived at <location>` (a playtest arrives at spawn; `-VoxelPlaytestResume` arrives where the player left); inspect the standing player, then run a bounded walk to check ground collision
- the FPS chart average at 1920x1080 (measured after an 8 second settle): the target is 144 or more at Medium quality with Normal far terrain detail. A playtest runs at Epic, which may run lower: add `-Commands "scalability 1"` to measure Medium
- GPU, RenderThread and GameThread frame times
- compare frame rates only between runs in a matched far-terrain state: each run grows the far terrain's disk cache (`Saved/HorizonCache/`) and slows the next. To compare something else, such as two versions of the lighting, capture both with `-Commands "voxel.Horizon 0"`
- the voxel lighting runs: ray tracing and Lumen are off by design (`Config/DefaultEngine.ini`), so there is no ray tracing line to look for; instead the log says `Light: spread N slots in the last second` (`LogVoxelLight`) while terrain loads, and shows no shader error for `VoxelLight` (`LogShaderCompilers`). See section 9

Look at `Saved/Screenshots/Captures/playtest/playtest.png` and describe it. Check that no crash reporter was left open and no new folder appeared in `Saved/Crashes`. Never capture the desktop.

For horizon changes, compare the same spawn and camera with the horizon off and on. These are runtime checks; no automated test suite is added. Use `-NoDebugExecBindings` and `viewmode lit` so Unreal's debug shortcuts cannot change the measured render mode. Automated playtests ignore physical gameplay input; `-VoxelPlaytestWalk` still moves the player through its timer.

```powershell
foreach ($horizon in 0, 1) {
    & "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\VoxelTech.uproject" -game -RenderOffScreen -ForceRes -windowed -ResX=1920 -ResY=1080 -nosound -NoDebugExecBindings -ExecCmds="viewmode lit, r.VSync 0, t.MaxFPS 0, voxel.Horizon $horizon" -VoxelPlaytest="$PWD\Saved\Screenshots\horizon_$horizon.png" -VoxelPlaytestView=first -VoxelPlaytestSettle=60 -log="Horizon_$horizon.log" | Out-Null
}
```

Check `Saved/Logs/Horizon_1.log` for `Horizon: generator ready in ... seconds`, `Horizon coverage ready after ... seconds: <stats>` and `Horizon detail complete after ... seconds with N workers: <stats>` (LogVoxelTerrain) before its FPS chart starts. For a steady-state comparison pass the capture script's own `-Settle 60` (it already adds `-VoxelPlaytestSettle=15`, and the first one on the command line wins, so `-Options "-VoxelPlaytestSettle=60"` does nothing). To time building after arrival rather than the disk cache, add `-Commands "voxel.Horizon.DiskCache 0"`. The stats read `Horizon: wanted N, drawn N, queued N, building N, resident N tiles (X MiB), built N (X s), from disk N, dropped N`, and the playtest logs them again when it ends (`LogWorkStats`). If coverage is not ready when the FPS chart starts, increase `-VoxelPlaytestSettle` and repeat the comparison. Report both FPS averages and frame times. Inspect the enabled image for distant land, water, narrow spires and tree silhouettes, without holes, overlap with detailed terrain, or an edge of the world where land should sink below the horizon. Defaults are 8 km reach (`voxel.Horizon.Distance 8000`), a 4-pixel cell target (`voxel.Horizon.PixelError`), 1 generator column per cell side (`voxel.Horizon.Samples`) and no extra surface reads (`voxel.Horizon.SurfaceSamples 1`), a 384 m near terrain radius (`voxel.Horizon.DetailDistance`), a 150000 m planet (`voxel.Horizon.PlanetRadius`), half the logical cores as workers (`voxel.Horizon.Workers 0`), a 256 MiB tile cache (`voxel.Horizon.CacheMiB`) and a 1024 MiB disk cache (`voxel.Horizon.DiskCacheMiB`). Finite reach fades far terrain out over its last 15% under a light distance fog; `voxel.Horizon.Distance 0` reaches the whole world and has neither. If no far terrain shows, `voxel.Horizon.Debug 16` draws it with Unreal's default material: grey land appearing then means the fault is in the materials, not in the tiles or the vertex factory.

`Tools/diagnostics/horizon_compare.ps1` captures quality stages side by side: 0 coarse 8 px, 1 medium 6 px, 2 default 4 px, 3 fine 3 px, 4 fine 2 px, 5 quality 2 px with 2 samples. `-Stages 2,5` compares the default with the `horizon_quality` preset (pixel error 2, 2 samples, 384 MiB tile cache), which `Tools/play.ps1 -Preset horizon_quality` also selects for playing. Finer stages can cost frames and settling time. Results include FPS, GPU and thread times and the `Horizon:` log lines in `Saved/Diagnostics/Horizon/<prefix>/summary.json`.

For the cost of the far terrain without the game, server or GPU, run `cargo run -q --release --manifest-path crates/Cargo.toml -p meshstat -- --horizon 8000`. It builds the tiles a camera 2 blocks over spawn wants out to 8000 blocks and prints the generator's column costs and, per level, the tiles, build ms (read, light, mesh), columns, quads and graphics MiB. Options: `--pixel-error`, `--samples`, `--surface-samples`, `--above`, `--planet`, `--near` and `--seed`. At the defaults (pixel error 2, seed 15548066718836185462) it builds about 22,800 tiles and 26 million quads (597 MiB) in about 143 seconds on 28 threads from nothing; at `--pixel-error 4`, 7,411 tiles, 8.1 million quads (187 MiB) in 52 seconds. Run it before and after a change to `crates/horizon` or to worldgen's `columns/far.rs`, and compare the numbers. It measures cost, not looks: judge looks with the playtest.

To check that the far terrain's materials and vertex factory compile (shader model 6):

```powershell
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\VoxelTech.uproject" -run=CompileShadersTestBed -TargetPlatform=Windows -CacheShaderFormat=PCD3D_SM6 "-Materials=/Game/Horizon/M_VoxelHorizon.M_VoxelHorizon+/Game/Horizon/M_VoxelHorizonWater.M_VoxelHorizonWater" -ExcludeGlobalShaders -ExcludeDefaultMaterials -NoShaderDDC -nullrhi -unattended -nosplash -nop4
```

It must report 0 errors. Add `-ini:Engine:[ConsoleVariables]:r.DumpShaderDebugInfo=1`, and each material's `Saved/ShaderDebugInfo/PCD3D_SM6/<material>/Default/FVoxelHorizonQuadVertexFactory/` lists the compiled passes.

Far terrain reads only the generator and the sections players edited (the `section` rows marked `edited`), never what near terrain holds. An edited section replaces the generated blocks in the tiles it touches, and an edit rebuilds those tiles once edits pause for 0.25 seconds, with the camera standing still. With `voxel.Horizon.Stats 1` on, 80 quick `/setblock` lines at one spot raise the built count by about one per touched tile (8 seen), and removing them loads those tiles back from the disk cache. Unedited land must look the same whatever the player has loaded. To check an edit, build a tall marker with `/setblock` lines on land near spawn (see AGENTS.md) and capture it from beyond the near terrain radius (384 m), for example with `-VoxelPlaytestCamera` 1 km away: the marker must stand in the far terrain. Send the same lines with air afterwards; the section stays edited, so its air keeps hiding the generator's trees in those cells.

For an isolated diagnostic while memory is constrained, add `-AbortOnOtherUnreal -MinCommitHeadroomGiB 12` to `Tools/playtest_capture.ps1`. These opt-in guards check admission immediately before launch and stop only the verified owned game if another Unreal process appears or system commit headroom falls below the threshold. The mutex remains held through cleanup, and the reason is saved in `Saved/Diagnostics/Captures/<Name>/guard.json`. To isolate far terrain, use local `voxel.Horizon.DetailDistance 60` (the supported minimum) without changing the default 384 m radius. This changes the near-terrain workload, so its timings are diagnostic rather than a default-quality comparison.

Ray tracing is off, so there is no ray tracing geometry to count (`stat RayTracingGeometry` has nothing to report). The light on the detailed ring comes from the voxel lighting (section 9).

For long loading frames, look for `Connection FrameTick took ... seconds` (logged at 0.05 seconds or longer, including table updates and their callbacks), and `Horizon: generator ready in ... seconds`. The generator is made on a worker; `generator ready` is the total elapsed time since it was asked for, including the wait in the queue, building the native generator, setting up and trimming the disk cache, and the callback to the game thread, so do not treat it as native initialization time alone.

To locate a long frame, append `-trace=cpu,frame,task,bookmark,log,loadtime -statnamedevents -tracefile="Z:/Dev/VoxelTech/Saved/Profiling/horizon_cold_arrival.utrace"` to the capture's `-Options`, using a fresh filename and destination. CPU scopes include game, render and RHI threads; task events record scheduling and dependencies. Keep the offscreen launch and any GPU-sharing FPS cap. Trace overhead makes this a diagnosis run, not a comparable FPS measurement. Once the capture exits, run `powershell -File Tools/diagnostics/export_trace.ps1 Saved/Profiling/horizon_cold_arrival.utrace`. Insights runs hidden with `-NoUI -NullRHI -AutoQuit`; one analysis exports `threads.csv`, `timers.csv`, `events.csv`, `statistics.csv`, its log and an `export.json` with hashes into `Saved/Diagnostics/TraceExports/`. The script verifies each CSV contains data. `-StartSeconds 10 -EndSeconds 90` selects a trace-relative interval: `events.csv` keeps the full spans of events that overlap it, while `statistics.csv` clips durations to its Start/End bounds. `-Threads '*'` includes workers as well as the default `GameThread,Render*,RHI*`. Inspect the longest game-thread scopes and overlapping render/RHI work before attributing callback delay to a subsystem. Frame and task data remain in the original trace.

Repeat a playtest with `-VoxelPlaytestWalk` to inspect moving tile boundaries and coverage. Keep the walk within generated authoritative terrain; the horizon adds no collision. Use `-VoxelPlaytestView=front` or `behind` for a fixed camera variant and save a separate screenshot and log for each check.

For altitude and camera-jump transitions, add `-VoxelPlaytestHorizonTour`. It saves five `_tour_0` through `_tour_4` screenshots beside the requested screenshot: the normal view, 3 km overhead, 100 km overhead, a camera 5 km east and 1 km up, then the original view. The tour moves only its camera and skips chat, inventory, building, equipment and movement actions. Each stage settles for at least four seconds before capture; final timing starts after the tour. Add `-VoxelPlaytestHorizonTourCacheMiB=32` to reduce the cache at the 100 km stage and inspect whether coverage survives, then refines again after returning. Without this option the tour leaves the cache setting unchanged.

For a fixed whole-world view, use `-VoxelPlaytestOverviewHeight=100000`. Its 110-degree camera looks straight down at the world center while the pawn stays at spawn.

For changes to how block faces look (tiles, blending, raised details, detail patterns, random rotation), look at the ground three ways in one run, because each shows a different fault: a close view (details and blending), straight down (a pattern repeating from block to block, or a rotation seam), and far and low (streaks or flat lanes where faces meet the view at a grazing angle). Compare with the details off (`voxel.Terrain.DetailDistance 0`) in a second run:

```powershell
powershell -File Tools\playtest_capture.ps1 -Name ground -Settle 15 -Shots "close 12:00 60,256,50,70,-32;top 12:00 64,272,64,0,-89;low 12:00 64,255.5,40,90,-5"
powershell -File Tools\playtest_capture.ps1 -Name ground_flat -Settle 15 -Commands "voxel.Terrain.DetailDistance 0" -Shots "close 12:00 60,256,50,70,-32;top 12:00 64,272,64,0,-89;low 12:00 64,255.5,40,90,-5"
```

In `ground_top.png` no texture may visibly repeat every block or every 4 blocks; in `ground_low.png` the far ground must keep its details' shading without lines along block edges. Add `-Commands "t.MaxFPS 30"` while the owner is using the machine.

Details also have to show where the ground ends at an open edge: the top of a block standing alone or of a ledge, seen from a little above (eye height a block or two away from a 1-block step), keeps its tufts and bumps right up to the near edge, the same as flat ground beside it. Before a change to the details volumes (`crates/mesher/src/flat.rs`) or the walk (`DETAILS_HLSL`), run `python -I Tools\diagnostics\details_coverage.py` (and `--yaw 35`), which ports both: "now" must draw 100% of the details in view with 0% drawn on bare face in every scene. `cargo test --manifest-path crates/Cargo.toml -p voxeltech-mesher --test details_volume` checks the volumes' geometry. In the game, `voxel.Terrain.DetailsDebug 1` shows which part drew each detail (shell green, skirt red, a walk out of steps magenta) and `2` hides what skirts draw, as before they existed.

For initial loading frames, add `-VoxelPlaytestLoadingFrames`. It requests screenshots at 0.25, 1, 2, 3 and 5 seconds after spawn staging, named `<base>_load_0250ms.png` through `<base>_load_5000ms.png` beside the requested screenshot. Requests wait for the previous screenshot to finish; the log records each actual request time. The horizon tour takes precedence when both flags are supplied.

## 6. Weather (Rules 6 and 10)

Read the numbers `worldview` prints after its views (`--seed` from `worldgen`): deserts must be wet 0% of the time, oceans wetter and heavier than plains, plains windier on average than forests, and the "wet share by precipitation value" groups close to their values (0-9 near 5%, 40-49 near 45%).

Weather commands go through chat. Asking is open to all; changing is for operators, and a refusal must change no row:

```powershell
spacetime call --server local --anonymous voxeltech send_chat "\"/weather rain\""     # refused: not an operator
spacetime call --server local voxeltech send_chat "\"/weather thunderstorm 5\""     # the owner is an operator
spacetime call --server local voxeltech send_chat "\"/weather\""                    # tells the weather at spawn
spacetime call --server local voxeltech send_chat "\"/weather auto\""
spacetime sql --server local voxeltech "SELECT text, refused FROM chat_reply"
spacetime sql --server local voxeltech "SELECT * FROM forced_weather"
```

Capture each preset with `Tools/playtest_capture.ps1` (`-Name weather_rain -Chat "/weather rain 30"`; for the thunderstorm add `-Options "-VoxelPlaytestStrike"`), for `clear`, `overcast`, `mist`, `rain`, `snow`, `thunderstorm` and `sandstorm`, then send `/weather auto`. Each log must show `Weather ready` and the forced row (`Weather rows: <preset> forced`) and run on D3D12 (`shaderplatform=PCD3D_SM6`; `PCD3D_SM5` means the game fell back to D3D11, which cannot draw the terrain). Look at each `Saved/Screenshots/Captures/weather_<preset>/weather_<preset>.png`; the thunderstorm FPS average at Medium quality (`-Commands "scalability 1"`) is the one held to the 144 target.

## 7. Effects

Effects (`docs/effects.md`) are only for show, so the checks are definition checks, previews and captures.

1. `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate` passes, and fails on a copy of `definitions/` (in `Saved/Diagnostics`, checked with `--definitions <dir>`, deleted afterwards) with a block naming a missing effect, an effect mixing `per_second` and `burst` emitters, and a block with a misspelled trigger key (`"brake"`).
2. `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview <effect id>` for every changed effect: look at `Saved/Previews/Effects/effect_<id>.png`.
3. No code names an effect ID: `voxeltech:` effect IDs appear only in `definitions/`, docs and help text.
4. In the game, build a test scene with `/setblock` at absolute coordinates on spots that hold air (near x 64, z 64, 256 blocks from spawn, the ground's top is at height 271; `worldview --column <x>,<z>` prints any column, its first air is where a block goes; `67 271 64` is air), and look at it from fixed cameras with `-Shots`, not from the player's view: the behind camera sits about 3 blocks west of spawn, so a block placed there blocks the view. Add `log LogVoxelEffects Verbose` to `-Commands` to log the particle count every 5 seconds:

```powershell
$leaves = (63..65 | ForEach-Object { $x = $_; 67..69 | ForEach-Object { "/setblock $x 275 $_ leaves/oak" } }) -join "|"
$place = "/setblock 67 271 64 torch|" + $leaves
powershell -File Tools\playtest_capture.ps1 -Name fx_scene -Settle 30 -Commands "log LogVoxelEffects Verbose" -Chat $place -Shots "torch 00:00 69.6,272.2,64.5,180,-10;leaves 12:00 64.5,271.6,62.5,90,14"
powershell -File Tools\playtest_capture.ps1 -Name fx_debris -Settle 10 -Options "-VoxelPlaytestEffect=voxeltech:block_debris -VoxelPlaytestCamera=75.5,272.2,62.5,180,-6 -VoxelPlaytestTime=12:00"
powershell -File Tools\playtest_capture.ps1 -Name fx_cleared -Commands "log LogVoxelEffects Verbose" -Chat ($place -replace " torch", " air" -replace " leaves/oak", " air")
```

5. The cleanup log shows one `Effects: block <number> at <block> broke` line per removed block: that is the break effect playing. Debris takes the colors of the ground it plays on, so judge it against the same camera without the effect (or with `-Commands "voxel.Effects.Draw 0"`, which hides every particle): a difference that is only swaying plants means nothing played.
6. Leaves fall from the underside of leaf blocks and land on the ground below; none may hang in the air or sit on top of their own block.
7. Frame times: measure the scene once uncapped (no `t.MaxFPS`) when nothing else uses the GPU, against the same capture with `voxel.Effects.Draw 0`; the target stays 144 fps at Medium quality (`-Commands "scalability 1"`).

## 8. Biomes, landforms and rivers

For a change to `definitions/biomes/`, `definitions/landforms/`, `definitions/features/` or `crates/worldgen/src/generate/` (`docs/biomes.md`), with the seed of the server's world:

```powershell
cargo build -q --release --manifest-path crates/Cargo.toml -p blocktool -p worldview -p meshstat
crates\target\release\blocktool.exe validate
crates\target\release\blocktool.exe preview <changed feature ids>       # look at Saved/Previews/Features/feature_*.png
crates\target\release\worldview.exe --seed <seed> --out Saved\WorldView_a --at <x>,<z> --at <x2>,<z2>
crates\target\release\worldview.exe --seed <seed> --out Saved\WorldView_b --at <x2>,<z2> --at <x>,<z>
(Measure-Command { crates\target\release\meshstat.exe --radius 0 }).TotalSeconds   # three times
```

1. Every biome the change adds or tunes has a share in the whole-world line `worldview` prints, and none takes over (a new one above about 7% needs a reason). `--find "<biome name>"` gives a spot; `--at` there shows it close up (`terrain`, `biomes`, `landforms`, `landscape` layers), and `--column <x>,<z>` prints the ground and water of single columns (a wall, a canyon floor, a pool).
2. Repeatable in any order (Rules 4 and 7): the two runs draw the same views in opposite orders, and every PNG of a view hashes the same in both (`Get-FileHash`; compare `at1_*` of one run with the matching `at2_*` of the other).
3. No whole-world pass grows: `meshstat --radius 0` (the plan, then one chunk) stays about 2 s at 300,000 blocks. Per-column cost does not grow either: `meshstat --radius 3` (the plan and 49 chunks, about 3.7 s) takes the same before and after the change. Time both only on a quiet machine (no Unreal or rustc running), or the numbers mean nothing.
4. Towers, pits, cones and rings stand whole: `--column` across one where its landform meets another (a spire field at a mesa's edge) shows one flat top or floor and a clean wall, no trench around it, and the tower's own biome only where it rises clear of the hills.
5. Around `worldgen --rebuild` (after publish and `sync_content`), sections players edited stay as they were: `powershell -File Tools\snapshot_sections.ps1 -Action Capture -EditedOnly` before, `-Action Compare -EditedOnly` after, and `python -I Tools\edited_section_seams.py --seed <seed>` shows where the kept sections now meet ground of another height. First run `powershell -NoProfile -File Tools/worldgen/manage.ps1 pause` and wait for success. A timeout means a writer may still be active: do not proceed. Then hold the capture lock (`Tools\hold_capture_lock.ps1`) through publish, sync and rebuild. Release it and run `powershell -NoProfile -File Tools/worldgen/manage.ps1 resume` afterwards. The pause persists across manager restarts and game launches.
6. In the game, look from high up at a few changed biomes: `powershell -File Tools\biome_views.ps1 -Biomes "Badlands","Forest"` takes one shot per biome in one run (a `/tp`, then it waits until the player has landed and the land streams in; `worldgen --follow` must run). A fixed camera far from the player sees only the horizon there.

## 9. Lighting

For a change to the voxel lighting (`Source/VoxelLightRendering/`, `Source/VoxelTech/*/Lighting/`, `Shaders/Private/VoxelLight*`), to the light numbers `AVoxelSkyActor` hands it, to `crates/mesher/src/light.rs`, or to a block's `light`, `opaque` or model (`docs/lighting.md`):

1. The block table says what you expect: `cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- light-blocks` prints each variant's kind, filter, emitted light and shape cells (a torch reads `kind 2 filter 0 emit 14, 10, 6`, a lamp `kind 1 filter 15`, water `kind 0 filter 2`).
2. The debug views show which part of the light is wrong before any number is touched. One capture each, with `-Commands "voxel.Light.Debug N"`: 1 the traced shadow, 2 the sky light level, 3 the block light levels (in color), 4 ambient light only, 5 direct light only. In view 2 the sky is full in the open and falls off block by block into a cave mouth and under a canopy; in view 1 a tree shades the ground and a cave is not lit by the sun.
3. The look capture, before and after the change, at the spots and hours in `docs/lighting.md` (golden hour 19:15 to 19:45, dawn 04:40, noon 14:30, night 23:30), with `-Options "-VoxelPlaytestNoScreens"` so the HUD and screens stay out of the pictures. Put each pair side by side with `powershell -File Tools\diagnostics\contact_sheet.ps1 -Images before.png,after.png -Output Saved\Screenshots\sheet.png`, and describe what changed. The capture sends the player to the coast: its last shot sends them back to spawn and restores survival and `/weather auto`, so check `/gamemode` and the weather afterwards.
4. Frame time: the playtest check at Epic and with `-Commands "scalability 1"` (the target stays 144 fps at Medium), both versions with `-Commands "voxel.Horizon 0"` so the far terrain's growing cache does not decide the comparison (section 5). The lighting's passes read `VoxelLight.Spread` and `VoxelLight` in the GPU profile (`python Tools\diagnostics\read_gpu_profile.py Saved\Logs\<log> 0.25`); their measured cost is in `docs/lighting.md`.

## 10. Docs

The commands in AGENTS.md and HOWTOSTART.md must work as written.
