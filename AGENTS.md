# Project VoxelTech

Multiplayer game: Unreal Engine 5.8 C++ client + SpacetimeDB 2.12 server module (Rust).
The owner is new to Unreal. Explain Unreal-specific steps and say plainly when they must click something in the editor.

## Layout

| Path | What |
|---|---|
| `VoxelTech.uproject` | Unreal project (engine 5.8, C++ module `VoxelTech`) |
| `Source/VoxelTech/Public`, `Private` | Game C++ code, one folder per concern (`Connection/`, `Terrain/`, `Entity/`, `Items/`, `UI/`, ...) |
| `Source/VoxelTech/*/Chat/`, `Building/`, `Hud/` | The chat (`SVoxelChatBox`: one bottom-left glass box with players' heads from `Player/UVoxelPlayerHeadsSubsystem`, closed in the HUD, open in the chat screen), placing and breaking blocks (`UVoxelBuildingComponent`), and what stays on screen while playing (`SVoxelHud`: aiming ring, the look-at panel at the top middle, the minimap (`Map/SVoxelMinimap`) with the world strip (`Inventory/SVoxelWorldStrip`, two to a row, no glass) under it at the top right, stat bars at the bottom right, chat box, craft queue strip, hotbar). The look-at panel (`Hud/Look/SVoxelLookPanel`, after Jade) describes what the crosshair is on (`FVoxelLookTarget`: a block now, a creature later) through the mode the console variable `voxel.Hud.LookInfo` names: `debug` (default while we develop: variant, palette number, facing, position, face, chunk, section, light, biome, break time, edited), `friendly` (the name) or `off`; a mode is one `IVoxelLookMode` registered in the panel. Chat commands live on the server: `spacetimedb/src/chat/commands/`, one entry per command. |
| `Source/VoxelTech/*/Weather/` | The weather the player sees and hears (`UVoxelWeatherSubsystem`): clouds, fog, rain, snow and dust around the camera, how dark storms make the sky (passed to `Sky/`), wind for plants and leaves, lightning and tumbleweeds (effects, one handler per kind in `Weather/Effects/`), generated sound. How weather works and its definition formats: `docs/weather.md`. |
| `Source/VoxelTech/*/Effects/` | Visual effects (`UVoxelEffectsSubsystem`): particles from `definitions/effects/` run by `crates/effects` through the bridge (a torch's fire, falling leaves, debris where a block breaks), each particle a small voxel shape (a leaf, a chunk, a puff), drawn as one batch per shape (`AVoxelEffectsActor`, `M_VoxelEffect`, and `M_VoxelEffectSeeThrough` for smoke), and the flicker of block lights. `Play` runs an effect once anywhere (items, spells, attacks). How it works and the format: `docs/effects.md`. |
| `Source/VoxelTech/*/Map/` | The minimap (`SVoxelMinimap`, placed by the HUD) and its picture (`UVoxelMapSubsystem`): 300 by 300 texels, one per block column, read from the loaded sections (`SampleColumn`) for about 0.3 ms a frame; column (x, z) stays on texel (x mod 300, z mod 300), so moving draws only the columns that came in, and a changed section or an arriving cell (`UVoxelSectionCells::OnCellReceived`) redraws only its chunk columns. A block's color is the average color seen looking down on it (`top_color` in `crates/mesher`, through the bridge), so a new block needs no code. Big batches of drawing (a refill, land arriving) log their cost (`Minimap: read ...`, LogVoxelTerrain). |
| `Source/VoxelTech/*/Sky/` | Day and night (`UVoxelSkySubsystem`, `AVoxelSkyActor`): turns the sun, adds the moon's light, the moons, the stars and the Milky Way (art from Unreal's CelestialVault plugin, which needs DaySequence), and owns light levels and exposure (the weather passes its darkness and lightning flashes). How it works, a world's `sky` section and `/time`: `docs/sky.md`. |
| `Source/VoxelTech/*/Inventory/`, `Crafting/`, `Bookmarks/`, `History/` | The inventory screen (Tab, `FVoxelInventoryScreen`): on the left the player's picture between the world strip (`SVoxelWorldStrip`: clock, weather, temperature, humidity, wind; the HUD shows it too, under the minimap) and the stat bars (`Player/SVoxelStatBars`), then the Equipment panel, in the center the Crafting panel with the 3x3 grid (`SVoxelCraftingPanel`) above the backpack and belt with the queued crafts in a column (`SVoxelQueueColumn`) beside them, on the right JEI (`SVoxelItemBrowser`: the item list `SVoxelItemList` with All, Bookmarks and History tabs, which turns into an item's recipes or uses, `SVoxelRecipeView`, on R / U); the HUD's craft queue strip (`SVoxelCraftQueue`). `UVoxelCraftingSubsystem` and `UVoxelBookmarksSubsystem` read the server's crafting grid, `my_craft_job` and `my_bookmark` and send requests; `UVoxelHistorySubsystem` keeps the last 50 items looked up on this computer. |
| `Source/VoxelTech/*/UI/` | The screen framework (after modern GregTech's ModularUI 2): a screen is a `FVoxelScreen` built from the shared widgets in `UI/Widgets/`, in the one theme `FVoxelTheme`. UI look and behavior: `docs/design.md`. |
| `Source/VoxelTech/*/ModuleBindings/` | **Generated** by `spacetime generate`. Never edit by hand. |
| `Source/VoxelTech/VoxelTech.cpp`, `.h` | Module entry, also written by `spacetime generate` |
| `Plugins/SpacetimeDbSdk/` | Vendored SpacetimeDB Unreal SDK, tag `v2.12.0` (commit 2f8905d). Never edit. |
| `spacetimedb/` | Server module (Rust). Read `spacetimedb/AGENTS.md` before changing it. |
| `spacetimedb/src/crafting/`, `bookmarks/` | Crafting in each player's 3x3 crafting grid (a `CraftingGrid` container) with the recipes in `definitions/recipes/`, shaped or shapeless (`crates/content` matches the grid for the server and the game; `fill_grid` puts a recipe's items in the grid, `craft_grid` takes them and queues the job, `empty_grid` puts them back; a scheduled timer gives each result), and the bookmarks of the recipe browser. How it works: `docs/crafting.md`. |
| `definitions/` | Game content as JSON, one file per definition (`blocks/stone.json`). Not `content/`: Windows ignores case, so Unreal would take it for its `Content/` folder. Block format: `docs/blocks.md`; biomes, landforms (`landforms/`: mesas, spires, canyons, volcanoes, dunes, sea cliffs, fjords, atolls, sinkholes) and features (trees, rocks, pools): `docs/biomes.md`; creatures (and their `stats`), wearables, items and pixel icons (`icons/`): `docs/entities.md`; precipitation, weather types and weather effects: `docs/weather.md`; visual effects (`effects/`, particles blocks play): `docs/effects.md`; a world's day and night (`sky`): `docs/sky.md`; recipes (`recipes/`): `docs/crafting.md`. |
| `crates/` | Native Rust workspace: `content` (loads, checks and bakes definitions; shared with the server module), `blocktool` (checks definition files, renders block, creature, effect and feature previews), `movement` (creature movement, shared by the game and the server), `picture` (draws voxels into previews and item icons), `worldgen` (generates the spawn area and stores it on the server; `--follow` keeps generating the land around online players), `worldview` (draws maps of the generation and prints weather numbers per biome), `weather` (the weather at any place and time, from the world seed, UTC time and the server's weather rows; used by the game, the server's `/weather` and worldview), `sky` (the time of day and where the sun and moons stand, from the world's `sky` section, UTC time and the server's `world_clock` row; used by the game and the server's `/time`), `meshstat` (counts mesh triangles around spawn, flat and with voxel detail), `effects` (runs visual effects as particles for the game and blocktool's previews; never the server) |
| `crates/mesher/`, `crates/bridge/` | Section and creature meshing and the tile atlas; `bridge` is the C library (`include/voxeltech_bridge.h`) the Unreal module links. The Unreal targets build it with cargo in a pre-build step. |
| `Tools/setup_horizon_assets.py` | Creates the far-terrain (horizon) materials in `Content/Horizon/`. Headless, like the line below, with this script instead. |
| `Tools/horizon_compare.ps1` | Captures the horizon at rising quality settings (cell size in pixels, error-driven splits, memory budget) at one fixed 1080p camera, with 45 seconds of settling, loading frames, binary hashes, queue counters and frame times. Saves results in `Saved/Diagnostics/`; `-Stages 1,3` compares the previous default with the current one. |
| `Tools/export_trace.ps1` | Exports a completed `.utrace` with Unreal Insights hidden, `-NoUI -NullRHI -AutoQuit`: thread/timer lists, CPU timing events and timer statistics under `Saved/Diagnostics/TraceExports/`. See `docs/verification.md` for capture flags and time/thread filters. |
| `Tools/biome_views.ps1` | Captures the player hovering 60 blocks above the nearest spot of each biome (`-Biomes "Snowy Peaks","Forest"`), looking down at the land and the horizon, into `Saved/Screenshots/<prefix>_<biome>.png`. Needs the server and `worldgen --follow` running; it uses creative mode and puts survival back at the end. |
| `Tools/memory_probe.ps1` | Runs the game headless (`-nullrhi`, no window or GPU) and samples its private memory and the machine's free commit memory every 10 seconds, then prints when it connected, subscribed and arrived (`-Name baseline`, `-Commands "voxel.Horizon 0"`). Stops the game if free commit memory falls below 6 GiB, and waits its turn like the playtest capture (every game logs in as the same player). Use it to check what the game loads at connect. |
| `Tools/setup_weather_assets.py` | Creates the weather assets in `Content/Weather/` (wind values `MPC_Weather`, the weather map `RT_WeatherMap`, the precipitation and lightning materials). Run it before `setup_editor_assets.py`, whose plant and leaves materials use them. Headless, like the line below, with this script instead. |
| `Tools/snapshot_sections.ps1` | Captures section hashes before world expansion (`-Action Capture`) and proves every existing row was preserved afterward (`-Action Compare`). Stores the manifest under `Saved/Worldgen/`. Add `-EditedOnly` around `worldgen --rebuild`, which regenerates everything else: it then proves the sections players edited were left alone. |
| `Tools/warm_snapshot_cache.ps1` | Read-only Windows file-cache warmup for the exact immutable snapshot `00000000000000192653.snapshot_dir` under replica `2000000`. Run in a hidden helper. Uses at most 8 parallel readers with reused 64 KiB buffers, rejects reparse entries, and reports only files, bytes, errors, timeouts and elapsed seconds. `-TimeoutSeconds 120` is a cooperative deadline between reads; it never writes snapshot data or reads keys or another snapshot. Logical read rate does not prove recovery speedup. |
| `Tools/hold_capture_lock.ps1` | Holds the playtest capture lock (the mutex `playtest_capture.ps1` and `memory_probe.ps1` take) while the live world changes (publish, `sync_content`, `worldgen --rebuild`, a game build), so no capture starts mid-change. Start it hidden; it waits for a running capture, writes `Saved/Diagnostics/capture_lock.held` once it owns the lock, and lets go when `Saved/Diagnostics/capture_lock.release` appears (or after `-MaxMinutes`). |
| `Tools/capture_desktop.ps1` | Captures all monitors with GDI when the owner explicitly requests a desktop screenshot (`-OutputPath Saved/Screenshots/desktop.png`). Works without DirectX. For normal game checks, use the playtest capture instead. |
| `Tools/close_benchmark_windows.ps1` | Lists Explorer windows strictly below this project's `Saved/Profiling/FPSChartStats/`. Add `-Close` to save a path manifest in `Saved/Diagnostics/` and close only those verified windows normally. |
| `Tools/gpu_device_probe.ps1` | Builds `Tools/GpuDeviceProbe.cpp` under `Saved/Diagnostics/` and checks D3D12 hardware-device creation plus normal direct, compute and copy queues without Unreal, a window or world writes. Prints HRESULTs and releases every resource. |
| `Tools/playtest_capture.ps1` | Serializes captures with a named Windows mutex, then waits until no Unreal process has run for 3 seconds before launching. Holds the mutex through the final summary; `-WaitMinutes` bounds both waits. For looks, take several shots in one run instead of one capture per view: `-Shots "noon 12:00 64,256,64,90,10;night 00:00 64,256,64,90,8"` (name, hh:mm or clock, camera X,Height,Z,Yaw,Pitch or `-` for the player's view, then optional chat lines split by `\|`) saves `Saved/Screenshots/<Name>_<shot>.png`, about 4 seconds per shot after one start, with no frame timing. The game always renders off screen (`-RenderOffScreen -ForceRes`, still 1920x1080): no window opens, so a capture never takes the owner's focus, keyboard or mouse, and the screenshot (screens included) still saves. `-Window` shows a window, only when the owner asks to watch. While the owner uses the GPU (another game), add `-Commands "t.MaxFPS 30"` and treat the frame times as not comparable. Opt-in `-AbortOnOtherUnreal` and `-MinCommitHeadroomGiB 12` guard admission and the owned game loop; abort reasons are saved under `Saved/Diagnostics/CaptureGuard_<Name>.json`. |
| `Tools/play.ps1` | The owner's one command to play: starts the database server and `worldgen --follow` (each in a minimized window, only when not already running; worldgen starts again if it stops), waits out a running build and a capture (the capture mutex, only probed, never held while playing), then opens the game in a window (`-Editor`: the editor). It opens a window, so agents never run it. |
| `Tools/database_console.ps1` | Inspects a standalone server's console from a separate hidden PowerShell process. Requires its exact PID, UTC start time, executable and allowed console PIDs. `-Shutdown` sends Ctrl+C only after revalidating identity and console membership; unknown members or an unavailable console abort without a signal. The caller holds the playtest capture mutex through service recovery. It never forces termination. |
| `Tools/setup_editor_assets.py` | Creates the terrain, water and creature materials and the Terra level (see HOWTOSTART.md). Headless: `UnrealEditor-Cmd.exe "$PWD\VoxelTech.uproject" -run=pythonscript -script="$PWD\Tools\setup_editor_assets.py" -unattended -nosplash -nullrhi` |
| `crates/worldgen/src/module_bindings/` | **Generated** Rust client bindings (`spacetime generate --lang rust`). Never edit by hand. |
| `spacetime.json` | CLI config: `local` server, database `voxeltech` |
| `Config/DefaultGame.ini` | Server URI and database name for the client |

The client connects in `UVoxelConnectionSubsystem` (a game instance subsystem), which starts with the game and auto-ticks the connection. Gameplay code gets the connection with `GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection()`.

## Toolchain (all on Z: except the Windows SDK)

- Engine: `Z:\Program Files\Epic Games\UE_5.8`
- Compiler: VS 2022 Build Tools at `Z:\VisualStudio\BuildTools2022` (MSVC 14.44, Windows SDK 10.0.22621). No Visual Studio IDE.
- Rust: `RUSTUP_HOME=Z:\Dev\Tools\rustup`, `CARGO_HOME=Z:\Dev\Tools\cargo`, target `wasm32-unknown-unknown`
- SpacetimeDB CLI: `spacetime` (2.12.0), in `%LOCALAPPDATA%\SpacetimeDB`
- Unreal MCP: the engine's experimental `ModelContextProtocol` plugin starts with the editor at `http://127.0.0.1:8570/mcp` (port set in `Config/DefaultEditorPerProjectUserSettings.ini`, registered for Claude Code as `unreal-voxeltech` in `.mcp.json`).

## Commands (PowerShell, from the project root)

```powershell
# 1. Local database server (keep it running; data stays in .spacetime-data/)
spacetime start --data-dir .spacetime-data --listen-addr 127.0.0.1:3000

# 2. After changing spacetimedb/src: publish, then regenerate the client bindings
spacetime publish --yes
spacetime generate --lang unrealcpp --uproject-dir . --unreal-module-name VoxelTech --yes
spacetime generate --lang rust --out-dir crates/worldgen/src/module_bindings --module-path ./spacetimedb --yes

# Generate the spawn area and store it (needs the server running; connects as the server owner, the CLI's login).
# Add --rebuild after changing a world's terrain definition, to clear the old sections first.
cargo run -q --release --manifest-path crates/Cargo.toml -p worldgen
# Keep this running next to the database server, so the world grows around players: it generates and stores the
# missing chunk columns within --radius chunks (default 26) of every online player, nearest first. Stop it with Ctrl+C.
cargo run -q --release --manifest-path crates/Cargo.toml -p worldgen -- --follow

# Draw maps of the generation into Saved/WorldView/index.html (no server needed). Prints land share,
# height percentiles and biome shares per view, then weather per biome (wind, precipitation value, how often wet,
# which weather covers it). Use the seed worldgen prints to see the server's world.
# Add --at <x>,<z> (repeatable) for a 1 km close-up anywhere; its "Landscape" layer shows every tree and rock.
cargo run -q --release --manifest-path crates/Cargo.toml -p worldview -- --seed 7392935333446433019
# Where to find a biome: prints the dry spot of it nearest to spawn, by the sea, and the camera yaw facing the sea
# (for /tp and -VoxelPlaytestCamera), then stops: add --find Beach. --column <x>,<z> (repeatable) prints a column's top block,
# first air, water and biome, for /setblock and /tp heights. A biome with no shore within 16 km (peaks, inland
# forests) gives its nearest dry spot instead.

# 3. Build the editor target (close the Unreal Editor first, or use Live Coding with Ctrl+Alt+F11)
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" VoxelTechEditor Win64 Development -Project="$PWD\VoxelTech.uproject" -WaitMutex

# 4. Open the editor
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\VoxelTech.uproject"

# Count mesh triangles around spawn (flat faces vs voxel detail, and the leaves' share), with no server.
# Run it before changing the mesher or the detail ring.
cargo run -q --release --manifest-path crates/Cargo.toml -p meshstat -- --radius 1

# Check every definition file, and render block previews to Saved/BlockPreviews/ (all blocks, or the IDs given)
cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate
# (add --definitions <dir> to check a copy of the definitions somewhere else)
cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:stone
# Prove a change to the bakers (crates/mesher atlases, details, glow) leaves existing blocks as they were: one line per
# variant with a hash of its face tiles and its details tiles (RGB and height only). Copy definitions/ somewhere under
# Saved/ first and pass it with --definitions, save the output before and after the change, then compare the two files.
cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- atlas-hashes
# A creature as it starts, or wearing one wearable or item (docs/entities.md); an icon, scaled up
cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:player
cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:heart
# An effect as a strip of frames seen from the side, played from a block that uses it (docs/effects.md)
cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:torch_fire
# A feature (tree, rock, pool) as three samples on a plate of ground (docs/biomes.md)
cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- preview voxeltech:willow_tree
# Item icons as a 1080p slot shows them, enlarged, on a dark slot and a light background (Saved/BlockPreviews/item_icons.png),
# and the frames of animated ones (item_icon_<id>_frames.png); every item when no ID is given (docs/blocks.md, Icon).
# Before changing icons, keep a copy of item_icons.png and pass it with --compare: icons_before_after.png shows both.
cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- item-icons voxeltech:torch voxeltech:stone

# Server logs and data (`spacetime sql` connects as its own client, so the CLI shows up as an online player)
spacetime logs --server local voxeltech
spacetime sql --server local voxeltech "SELECT * FROM player"

# Playtest check: runs the game off screen (no window, so it never takes the owner's focus or input), records 5 s of
# frame timing (FPS chart) and one GPU profile into Saved/Logs/Playtest.log, saves what the player sees to
# Saved/Screenshots/playtest.png, then quits. Prefer Tools\playtest_capture.ps1, which adds these flags and waits its turn.
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\VoxelTech.uproject" -game -RenderOffScreen -ForceRes -windowed -ResX=1920 -ResY=1080 -nosound -ExecCmds="r.VSync 0, t.MaxFPS 0" -VoxelPlaytest="$PWD\Saved\Screenshots\playtest.png" "-log=Playtest.log"
# Options: -VoxelPlaytestView=behind|front (see the player), -VoxelPlaytestWalk (keep walking forward),
# -VoxelPlaytestInventory (open the inventory; the screenshot then includes screens),
# -VoxelPlaytestUndress / -VoxelPlaytestDress (ask the server to take every worn item off, or wear every wearable
# in the backpack; this changes the saved inventory), -VoxelPlaytestSettle=N (seconds of warm-up before measuring, default 8),
# -VoxelPlaytestChat="/gamemode creative|/fly" (sends chat lines), -VoxelPlaytestTake=<item>, -VoxelPlaytestLook=<pitch>,
# -VoxelPlaytestScreen=inventory|chat (creative is the inventory too), -VoxelPlaytestRecipe=<item id> (opens the inventory showing
# that item's recipes in its right panel), -VoxelPlaytestUse=place|break (-VoxelPlaytestHold=N), -VoxelPlaytestFly
# (chat and building change the saved world and the player's game mode: put them back afterwards)
# -VoxelPlaytestCamera=X,Height,Z,Yaw,Pitch (blocks and degrees) captures from a fixed spot instead of the player's view.
# -VoxelPlaytestShots="name time camera [chat|chat];..." saves several views in one run (<screenshot>_<name>.png, no
# frame timing): each shot holds its time (hh:mm or clock), looks from its camera (as above, or - for the player's view)
# and sends its chat lines. Tools\playtest_capture.ps1 -Shots passes it. Use it for every look check with more than one view.
# A playtest arrives at spawn so its numbers compare between runs; -VoxelPlaytestResume arrives where the player left instead.
# To capture somewhere else, run worldgen --follow and send -VoxelPlaytestChat="/tp <x> <y> <z>".
# -VoxelPlaytestLoadingFrames saves loading screenshots at 0.25, 1, 2, 3 and 5 seconds after spawn staging.
# -VoxelPlaytestHorizonTour captures ground, high-altitude, distant-camera and return views without moving the pawn.
# Add -VoxelPlaytestHorizonTourCacheMiB=32 to exercise a live cache reduction. See docs/verification.md.
# The sky stays at noon on the playtest's machine, so captures compare between runs: -VoxelPlaytestTime=00:00 (any hh:mm)
# holds another hour there; -VoxelPlaytestTime=clock follows the world's clock, which -VoxelPlaytestChat="/time set midnight"
# (or sunrise, noon, sunset, hh:mm) and "/time moon full" (or new, first, last) jump forward for everyone. See docs/sky.md.
# -VoxelPlaytestStrike strikes lightning 300 m in front of the camera just before the screenshot
# (-VoxelPlaytestStrike=<meters> strikes that many meters away; force a preset with
# -VoxelPlaytestChat="/weather thunderstorm 30"; forced weather stays on the server until /weather auto).
# -VoxelPlaytestEffect=<id> plays an effect once (voxeltech:block_debris) on the ground 8 blocks in front of the camera just
# before the screenshot; in a running game the console command voxel.Effects.Play <id> does the same.
# -Commands "voxel.Effects.Draw 0" hides every effect particle, to compare a capture or its frame time without them.
# To build a test scene, send /setblock <x y z> <block|air> [facing] lines (operators, on generated land) with absolute
# coordinates: -VoxelPlaytestChat="/setblock 67 252 64 torch" (near x 64, z 64 the ground's top is at height 252; spawn itself is at x -192, z -192, ground's top 258). `worldview --column <x>,<z>` prints any column's height.
# A facing (north, east, south, west) turns the block: "/setblock 67 253 64 torch north" is a wall torch facing north, on the block south of it.
# Avoid ~ (from the player): a run sometimes arrives in the air or away from spawn, and its ~ lines land elsewhere.
# They change the saved world and mark its sections edited for good: put blocks where there was air and send the
# same lines with air afterwards; a replaced ground block is not restored.
# Other threads run games on this machine too, and a game sharing the GPU falls back to D3D11 with skewed numbers:
# Tools\playtest_capture.ps1 waits until no Unreal process runs, captures, and prints the timing and any fallback.
# Read the GPU passes of a log with: python Tools\read_gpu_profile.py Saved\Logs\<log> 0.25

# Headless smoke check: the game must log "Connected as" and "Subscribed:" (LogVoxelConnection) in Saved/Logs/VoxelTech.log.
# It does not quit by itself: stop it with Ctrl+C or by its process ID once those lines appear.
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\VoxelTech.uproject" -game -nullrhi -unattended -nosplash -nosound -log
```

A schema change that breaks existing rows needs `spacetime publish --delete-data --yes` (wipes the local database). Ask before running it. A wipe gives the world a new random seed, which would move spawn and every spot written down here: note the seed first (`spacetime sql --server local voxeltech "SELECT * FROM world"`), and right after the wipe, before any worldgen stores land, run `spacetime call --server local voxeltech set_world_seed 1 <seed>`. Then run `worldgen` again to rebuild the spawn area.

A new column on an existing table keeps its rows only with `#[default(...)]`, and a list cannot have one (`Vec::new()` is not a constant), while the Unreal SDK cannot read an optional list (`Option<Vec<T>>` bindings do not compile). So a new list column means a wipe; check the Unreal bindings build (`spacetime generate` works from the module source, before publishing) before the first publish.

The server trusts the identity that first published the database (`server_owner`, recorded by `init`) for world writes. `init` only runs on a fresh or wiped database.

## Rules

- A new block, item, creature, wearable or world is a new file in `definitions/`, never a code edit that names it. To write a block, follow `docs/blocks.md`; a creature, wearable or item, `docs/entities.md`. Look at its preview before calling it done.
- Definitions reach the game through the server: after changing `definitions/`, publish and run `spacetime call --server local voxeltech sync_content` (`init` does not run on a republish).
- Never put non-Unreal files under `Content/` (any casing): Unreal tries to import them as assets.
- Verify finished work with the checks in `docs/verification.md`.
- Keep scripts and tools written to test, measure or debug something in the repository (a crate in `crates/` or a script in `Tools/`), documented in this file, so later agents can reuse them. Do not leave them in a temp folder.
- To see the game, use the playtest check above. Never capture the desktop: the owner may have other windows open.
- Never open a game window the owner did not ask for: start the game only through `Tools\playtest_capture.ps1` (off screen by default) or with `-RenderOffScreen -ForceRes`, so it never takes their focus, keyboard or mouse while they work or play. Headless checks (`-nullrhi`, commandlets) open no window either.
- Performance target: 144 fps at 1080p and above on an RTX 5080. Check it with the playtest check's FPS chart.
- Change the schema in `spacetimedb/src`, publish, regenerate both bindings (Unreal and Rust), then build. Bindings and the published module must stay in sync.
- Tune generation with `worldview`: change `definitions/worlds/*.json` or `crates/worldgen/src/generate/`, rerun it, read its numbers and look at the maps (`*_terrain.png`, `*_section.png`, `*_biomes.png`, `*_landscape.png`).
- The server and the game must be built from the same `crates/content`: after a change there, publish, run `spacetime call --server local voxeltech sync_content`, and rebuild the game, or the game rejects the server's definitions.
- World generation is a pure function of seed and position: never read neighbor chunks or shared mutable state in `crates/worldgen/src/generate/`.
- World generation stays local: a new system (landform, structure, pond) is worked out per column or per seeded grid cell, never by a pass over the whole world, so the world can grow without slowing every start. The coarse river map (`generate/rivers.rs`, cells 256 blocks wide) is the only whole-world pass; after a worldgen change, time `meshstat --radius 0` (it builds the plan, then meshes one chunk; about 2 s at 300,000 blocks, `Measure-Command` in PowerShell).
- A new biome, landform or feature (tree, rock, bush, pool) is a new file in `definitions/` listed where it is used (`docs/biomes.md`); only a new landform kind or feature shape needs code. Look at a feature's `blocktool preview` and the biome's `worldview` share and close-up (`--find`, `--at`) before calling it done. Biomes taken from other games keep only the idea: never copy their code, textures or data, and never open Terralith's files (its license forbids AI use).
- Write the server as the authority: clients call reducers, reducers validate using `ctx.sender()`. Never trust identity or game state sent by a client.
- Only the server moves items (`move_stack`, `quick_move`, `split_stack`, `creative_take`, `fill_grid`, `craft_grid`, `empty_grid`, `cancel_craft`) and changes blocks (`break_block`, `place_block`, and `put_block` for the operators' `/setblock`). Screens and the building component show the server's state and send requests; they never change it themselves.
- Where a block may go is its block file's `placement` (`docs/blocks.md`), never code that names it: a block that hangs (a torch on a top or a side, never under a block) faces away from what holds it, the game sends the face the player aimed at, and the server checks the block behind is solid. A block that hangs breaks with what holds it (`world/hanging.rs`), and in survival the breaker gets it. Sections store each block's facing (`facings`); blocks taking several cells (a bed, a flagpole) build on the same facing and breaking check. Aiming hits a plant only on its voxels, as drawn (`UVoxelTerrainSubsystem::IsAimedAt`); full blocks are whole cubes.
- Cheat commands are for operators only: `chat/commands/` checks `players::is_operator` before running one marked `for_operators`. The first player to join a world becomes an operator; the server owner always is.
- Players come back where they left: `player_location` is their saved position. The server moves a player with `players::move_player` (used by `/tp`), which raises the row's `moves`; the game jumps when `moves` rises, holds the player still until the ground there has loaded, and sends `moves` back with every `report_location`, so a report from before the move is ignored. The server does not run movement yet, but `players/speed.rs` refuses a report the player could not have reached since the last one (walk or fly speed and jump from the creature file, falling free) and sends them back; a new player's first report must be at the world's spawn. So a playtest reaches spawn with a real `/tp me` (the playtest player is an operator). Land appears around players only while `worldgen --follow` runs. The game receives only the sections near its player (`UVoxelSectionCells`, logged as `Section cells:`) and the sections players edited anywhere; a fixed playtest camera far from the player sees only the horizon there.
- Sections players edited are marked `edited`: `submit_section` and `clear_sections` (world generation) leave them alone.
- Creature movement lives in `crates/movement` so the server can run the same code: basic arithmetic and square roots only (exactly rounded everywhere; no sine, cosine or powers), 64-bit positions.
- A new visual effect (particles: a flame, smoke, falling leaves, debris) is a new file in `definitions/effects/`, named by the blocks that play it (`docs/effects.md`); look at its `blocktool preview` before calling it done. Effects run only in the game and never change the world: the server holds the state, the game plays what it implies.
- A new weather type, precipitation or weather effect is a new file in `definitions/` (`docs/weather.md`); only a new effect kind needs code (an `EffectKind` variant in `crates/content` for its settings, and one `IVoxelWeatherEffect` registered under its name in `UVoxelWeatherSubsystem`). Tune weather with the numbers `worldview` prints.
- Weather is a pure function of the world seed, position, UTC time and the server's `forced_weather` and `weather_offset` rows (`crates/weather`): never keep weather state the server does not hold, so every player sees the same weather. `/weather <preset>`, `/wind <n>` and `/precipitation <n>` change those rows and are for operators.
- The time of day and the moons are a pure function of the world's `sky` section, UTC time and the server's `world_clock` row (`crates/sky`): never keep a clock the server does not hold, so every player sees the same sky (`voxel.Sky.Hour` and `-VoxelPlaytestTime` are local test holds only). `/time set` and `/time moon` move that row forward, never back, and are for operators. A world's day length, sun and moons are its `sky` section, never code (`docs/sky.md`).
- The sky (`AVoxelSkyActor`) is the one owner of the sun, the moon's light, the sky light and exposure. Other code changes them through it (the weather passes its darkness and flashes), things that glow by themselves (rain, snow) follow `UVoxelSkySubsystem::GetDaylight`, and the far terrain's unlit material samples the sky light the sky actor sets.
- Client logs use the `LogVoxelConnection`, `LogVoxelTerrain`, `LogVoxelGameplay`, `LogVoxelItems`, `LogVoxelPlayer`, `LogVoxelWeather`, `LogVoxelSky` and `LogVoxelEffects` categories; the editor log is in `Saved/Logs/VoxelTech.log`.
- Keep `crates/bridge/include/voxeltech_bridge.h` in step with `crates/bridge/src/` by hand. Live Coding does not rebuild the Rust library: close the editor and build after changing `crates/`.
- The project runs on Unreal 5.8 while the SpacetimeDB Unreal SDK (`v2.12.0`) is only tested on 5.6. If a plugin build or runtime issue looks engine-related, suspect this first.
- Upgrading Unreal: wait until SpacetimeDB's Unreal SDK lists the new engine version, then update the plugin to the matching release tag together with the CLI.
