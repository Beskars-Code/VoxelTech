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

Each call must be refused with its own message, and the section count must not change:

```powershell
$seed = 7392935333446433019   # the world's seed: /seed in the game, or SELECT * FROM world
$air = "[" + ((1..3375 | ForEach-Object { "0" }) -join ",") + "]"
$level3 = "[[3,$air]]"; $level17 = "[[17,$air]]"   # a column's sections, each [level, blocks]
spacetime call --server local --anonymous voxeltech submit_sections 1 $seed 0 0 $level3   # only the server owner
spacetime call --server local voxeltech submit_sections 1 $seed 0 0 $level17              # above the world
spacetime call --server local voxeltech submit_sections 1 $seed 5000 0 $level3            # outside the border
spacetime call --server local voxeltech submit_sections 1 1 0 0 $level3                   # another seed: an old map's land
spacetime sql --server local voxeltech "SELECT COUNT(*) AS n FROM section"                # aggregates need an alias
```

While a `/newworld` is still removing the old map (`SELECT * FROM new_map` shows `clearing` true), the same call with the world's seed is refused too.

Also try a block number above the palette's highest and a section of the wrong length.

## 4. Repeatable generation (Rules 4 and 7)

Run `worldgen` twice and compare the sections and the palette after each run:

```powershell
cargo run -q --release --manifest-path crates/Cargo.toml -p worldgen
spacetime sql --server local voxeltech --format json "SELECT chunk_x, chunk_z, level, blocks FROM section"
spacetime sql --server local voxeltech "SELECT * FROM block_palette"
```

The rows must be identical (ignore the timing field), the palette numbers unchanged, and section IDs unchanged (sections are updated in place).

## 5. Unreal

Build the editor target (see AGENTS.md); it must succeed with no warnings from `Source/VoxelTech`. A no-op build shows no compiler output, so touch the `.cpp` files' dates (not their contents) when you need to see the compiler.

Run the playtest check from AGENTS.md (`-VoxelPlaytest`) and wait for it to quit by itself. From `Saved/Logs/Playtest.log`:

- `Terrain ready: ... sections in ... chunk columns` and `Arrived at <location>` (a playtest arrives at spawn; `-VoxelPlaytestResume` arrives where the player left); inspect the standing player, then run a bounded walk to check ground collision
- the FPS chart average at 1920x1080 (measured after an 8 second settle): the target is 144 or more
- GPU, RenderThread and GameThread frame times
- `Ray tracing is enabled`, and never `Ray Tracing is not enabled`

Look at `Saved/Screenshots/Captures/playtest/playtest.png` and describe it. Check that no crash reporter was left open and no new folder appeared in `Saved/Crashes`. Never capture the desktop.

For horizon changes, compare the same spawn and camera with the horizon off and on. These are runtime checks; no automated test suite is added. Use `-NoDebugExecBindings` and `viewmode lit` so Unreal's debug shortcuts cannot change the measured render mode. Automated playtests ignore physical gameplay input; `-VoxelPlaytestWalk` still moves the player through its timer.

```powershell
foreach ($horizon in 0, 1) {
    & "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\VoxelTech.uproject" -game -RenderOffScreen -ForceRes -windowed -ResX=1920 -ResY=1080 -nosound -NoDebugExecBindings -ExecCmds="viewmode lit, r.VSync 0, t.MaxFPS 0, voxel.Horizon $horizon" -VoxelPlaytest="$PWD\Saved\Screenshots\horizon_$horizon.png" -VoxelPlaytestView=first -VoxelPlaytestSettle=60 -log="Horizon_$horizon.log" | Out-Null
}
```

Check `Saved/Logs/Horizon_1.log` for `Horizon: generator ready` before its FPS chart starts. If preparation is still running, increase `-VoxelPlaytestSettle` and repeat the comparison. Report both FPS averages and frame times. Inspect the enabled image for distant land, water, narrow spires and tree silhouettes, without large feature slabs, holes or overlapping detailed terrain. Default settings remain whole-world coverage (`voxel.Horizon.Distance 0`), a 4-pixel projected-cell target, 384 m detailed distance, 4 workers, 2 uploads per frame and a 512 MiB charged tile mesh limit. The desired cut uses at most 75% of that budget (384 MiB), preserving room for overlapping replacements; the pixel target can remain unmet at the budget limit. `Tools/diagnostics/horizon_compare.ps1` captures the quality settings side by side (stage 1 is the previous default, stage 3 the current one) and writes FPS, GPU and thread times per stage to `Saved/Diagnostics/Horizon/<prefix>/summary.json`.

Far terrain keeps its true ground and water heights. Above 16 m sample spacing, forest crowns form a separate closed layer using rolled crown-only vertical bounds, clipped above ground, with an underside and no morph displacement. Water-bearing, elevated ice and edited samples exclude that layer. At 16 m and below, occupied feature bins retain the existing trees, rocks and narrow features. Aggregate crown footprints still follow coarse cells, so broad rooftops can remain when the cut cannot refine. Early fallback slopes or strips can remain during loading; a settled view does not prove the loading frames are clean. The disk cache (`Saved/HorizonCache/`) keys each world's folder on the tile format (version 7), a hash of the generator, content and mesher sources taken when the bridge is built (`crates/bridge/build.rs`, `vt_horizon_generator_hash`), the seed and the definitions, so any change there starts a fresh folder (older folders age out of the 512 MiB limit) and the first run rebuilds those tiles before a warm-cache comparison.

Far terrain reads only the generator and the sections players edited, never the near terrain's rows. Unedited land must look the same whatever the player has loaded. To check an edit, build a tall marker with `/setblock` lines on land near spawn (see AGENTS.md) and capture it from beyond the detailed radius (384 m), for example with `-VoxelPlaytestCamera` 1 km away: the marker must stand in the far terrain. Send the same lines with air afterwards; the section stays edited, so its strip keeps hiding predicted trees in that cell.

The persistent tile charge is `2 * canonical array bytes + 8192`, covering retained canonical data and requested GPU streams after removal of the full render CPU copy. Buffer diagnostics (`LogVoxelTerrain Verbose`) report per-section canonical allocation, requested GPU buffer bytes and retained upload bytes; distinguish 16-bit and 32-bit index sizes when comparing them. These figures do not measure physical GPU residency or bound temporary worker results, upload packing, queued old proxies and RHI reinitialization overlap. The unchanged 512 MiB limit and 75% desired-cut reserve are tile accounting policies, not a whole-process memory cap. Buffer-size evidence alone establishes neither image quality nor FPS, and canopy geometry adds work independently of buffer-copy savings.

For an isolated diagnostic while memory is constrained, add `-AbortOnOtherUnreal -MinCommitHeadroomGiB 12` to `Tools/playtest_capture.ps1`. These opt-in guards check admission immediately before launch and stop only the verified owned game if another Unreal process appears or system commit headroom falls below the threshold. The mutex remains held through cleanup, and the reason is saved in `Saved/Diagnostics/Captures/<Name>/guard.json`. To isolate horizon buffers, use local `voxel.Horizon.DetailDistance 60` (the supported minimum) without changing the default 384 m radius. This changes the near-terrain workload, so its timings are diagnostic rather than a default-quality comparison.

For the expanded detailed ring, add `stat RayTracingGeometry` to the capture's `-Commands` and inspect both `Requested Memory` (geometry the manager wants resident) and `Resident Memory` (currently allocated geometry) after settling. Compare them with `r.RayTracing.ResidentGeometryMemoryPoolSizeInMB` (400 MiB by default), a separate budget from the horizon's 512 MiB tile mesh residency. Requested memory above the pool can cause eviction even when resident memory looks bounded. The same values are recorded as `RayTracingGeometry/RequestedSizeMB` and `RayTracingGeometry/TotalResidentSizeMB` in CSV captures. Terrain participates in ray tracing within 128 m of component bounds while raster detail still reaches 384 m. Terrain refreshes this participation every 0.5 seconds even while the horizon is disabled or not ready, and immediately after mesh uploads. Check nearby lighting and the range boundary; procedural meshes still build their initial ray-tracing geometry.

For long loading frames, look for `Connection FrameTick took ... seconds` (logged at 0.05 seconds or longer, including table updates and their callbacks), `Horizon generator worker: queue ... seconds, create ... seconds`, and `Horizon generator completion: game-thread wait ... seconds`. Worker creation includes the native generator and disk-cache setup. The existing `Horizon: generator ready in ... seconds` is total elapsed time, including queue and callback waits; do not treat it as native initialization time alone.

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

Capture each preset with `Tools/playtest_capture.ps1` (`-Name weather_rain -Chat "/weather rain 30"`; for the thunderstorm add `-Options "-VoxelPlaytestStrike"`), for `clear`, `overcast`, `mist`, `rain`, `snow`, `thunderstorm` and `sandstorm`, then send `/weather auto`. Each log must show `Weather ready` and the forced row (`Weather rows: <preset> forced`) and run on D3D12 (`shaderplatform=PCD3D_SM6`; `PCD3D_SM5` means the game fell back to D3D11, which cannot draw the terrain). Look at each `Saved/Screenshots/Captures/weather_<preset>/weather_<preset>.png`; the thunderstorm FPS average is the one held to the 144 target.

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
7. Frame times: measure the scene once uncapped (no `t.MaxFPS`) when nothing else uses the GPU, against the same capture with `voxel.Effects.Draw 0`; the target stays 144 fps.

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
5. Around `worldgen --rebuild` (after publish and `sync_content`), sections players edited stay as they were: `powershell -File Tools\snapshot_sections.ps1 -Action Capture -EditedOnly` before, `-Action Compare -EditedOnly` after, and `python -I Tools\edited_section_seams.py --seed <seed>` shows where the kept sections now meet ground of another height. Hold the capture lock (`Tools\hold_capture_lock.ps1`) and stop `worldgen --follow` first, its restart loop too (the minimized `VoxelTech worldgen` window), or it starts again mid-rebuild; start it again afterwards as `Tools\play.ps1` does.
6. In the game, look from high up at a few changed biomes: `powershell -File Tools\biome_views.ps1 -Biomes "Badlands","Forest"` takes one shot per biome in one run (a `/tp`, then it waits until the player has landed and the land streams in; `worldgen --follow` must run). A fixed camera far from the player sees only the horizon there.

## 9. Docs

The commands in AGENTS.md and HOWTOSTART.md must work as written.
