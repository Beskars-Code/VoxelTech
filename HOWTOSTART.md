# How to start Project VoxelTech

Every session needs two things running: the **SpacetimeDB server** (the game's database) and the **Unreal Editor**. Start the server first.

## Quick start: one command

Once the first-time steps below are done, this starts everything and opens the game in a window:

```powershell
powershell -File Z:\Dev\VoxelTech\Tools\play.ps1
```

It starts the server in its minimized window and ensures the hidden world-generation manager is running. It respects a maintenance pause. Add `-Editor` to open the Unreal Editor instead (then click **Play**). The sections below do the same steps by hand.

## 1. Start the SpacetimeDB server

Open PowerShell and run:

```powershell
cd Z:\Dev\VoxelTech
spacetime start --data-dir .spacetime-data --listen-addr 127.0.0.1:3000
```

Leave that window open. It **is** the server: closing it stops the database.

Always pass `--data-dir .spacetime-data`. A plain `spacetime start` launches a different, empty server and the game will not find the `voxeltech` database.

Check it is up (in another window):

```powershell
spacetime sql --server local voxeltech "SELECT * FROM player"
```

### One time: enable background world generation

The world is generated around players as they move. Install its hidden background manager once:

```powershell
cd Z:\Dev\VoxelTech
powershell -NoProfile -File Tools/worldgen/manage.ps1 install
```

It starts now and at Windows sign-in, without a window. It stays running after the game closes and retries every 10 seconds when the worker stops or the local database is unavailable. Windows also restarts the manager after a failure. Direct editor launches and captures therefore have a follower too. Nothing starts the database automatically at sign-in; start it as above or use `Tools/play.ps1`.

Whenever a player is online, the follower stores missing land within 26 chunks (390 blocks), nearest first. It never regenerates stored land. It also creates the initial spawn area when a world needs one. Status and the latest worker output are available here:

```powershell
powershell -NoProfile -File Tools/worldgen/manage.ps1 status
Get-Content Saved/Worldgen/Follow/worker.log -Tail 20
```

Before publishing, syncing definitions, rebuilding, extending, or running another world writer, pause and wait for success:

```powershell
powershell -NoProfile -File Tools/worldgen/manage.ps1 pause
```

The pause waits for the worker to exit after its current operation. Initial spawn creation can take longer. A timeout leaves the pause requested and explicitly warns that maintenance is not safe yet; inspect `status` and wait, or use `pause -WaitSeconds 600`. Launching the game and signing in again both respect the pause. After maintenance, explicitly resume:

```powershell
powershell -NoProfile -File Tools/worldgen/manage.ps1 resume
```

`uninstall` pauses and stops the manager and removes Windows startup. A manual `cargo ... -- --follow` also respects the project pause and cannot run alongside another follower.

### Optional: generate or rebuild land manually

In another PowerShell window, with the server running:

```powershell
cd Z:\Dev\VoxelTech
& {
    powershell -NoProfile -File Tools/worldgen/manage.ps1 pause
    if ($LASTEXITCODE -ne 0) { throw 'Worldgen has not paused. Do not generate or rebuild yet.' }
    cargo run -q --release --manifest-path crates/Cargo.toml -p worldgen
    if ($LASTEXITCODE -ne 0) { throw 'Generation failed. Leave the follower paused until this is resolved.' }
    powershell -NoProfile -File Tools/worldgen/manage.ps1 resume
}
```

It prints where spawn is and how many sections it generated and stored. Running it again is safe: it produces the exact same world. After a change to how the world is shaped (`definitions/worlds/`), add `--rebuild` to clear the old terrain first.

To add fully rendered chunks around the existing spawn, use extension mode. It reads the server's published definitions, seed and palette, skips known columns, and leaves the stored spawn unchanged:

```powershell
& {
    powershell -NoProfile -File Tools/worldgen/manage.ps1 pause
    if ($LASTEXITCODE -ne 0) { throw 'Worldgen has not paused. Do not extend yet.' }
    cargo run -q --release --manifest-path crates/Cargo.toml -p worldgen -- --extend --radius 12 --dry-run
    if ($LASTEXITCODE -ne 0) { throw 'Extension planning failed. Leave the follower paused.' }
    ./Tools/snapshot_sections.ps1 -Action Capture
    if ($LASTEXITCODE -ne 0) { throw 'Snapshot capture failed. Leave the follower paused.' }
    cargo run -q --release --manifest-path crates/Cargo.toml -p worldgen -- --extend --radius 12
    if ($LASTEXITCODE -ne 0) { throw 'Extension failed. Leave the follower paused.' }
    ./Tools/snapshot_sections.ps1 -Action Compare
    if ($LASTEXITCODE -ne 0) { throw 'Snapshot comparison failed. Leave the follower paused.' }
    powershell -NoProfile -File Tools/worldgen/manage.ps1 resume
}
```

Radius 12 covers 25 by 25 chunk columns (375 m across). The supported maximum is 16. Run an extension while no game, other world writer or module publish is active. Interrupted work is kept in `Saved/Worldgen/pending-column.bin` and reconciled on the next extension; an edited or conflicting column stops recovery instead of replacing it. The horizon outside stored chunks is visual terrain and has no collision.

To look at the whole world as maps (no server or Unreal needed), run `cargo run -q --release --manifest-path crates/Cargo.toml -p worldview -- --seed <the seed worldgen printed>` and open `Saved/WorldView/Current/index.html` in your browser.

### First time only (or after changing `Source/` or `crates/`): build the game code

With the Unreal Editor **closed**, in PowerShell from `Z:\Dev\VoxelTech`:

```powershell
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" VoxelTechEditor Win64 Development -Project="$PWD\VoxelTech.uproject" -WaitMutex
```

This UE 5.8 installation skipped relinking after Rust-only changes even when `voxeltech_bridge.lib` was newer than the game DLL. The local project now disables that optimization in `Saved/UnrealBuildTool/BuildConfiguration.xml`:

```xml
<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration">
    <BuildConfiguration>
        <bIgnoreOutdatedImportLibraries>false</bIgnoreOutdatedImportLibraries>
    </BuildConfiguration>
</Configuration>
```

`Saved/` is ignored by Git, so a fresh checkout may need this setting. Merge the `BuildConfiguration` entry into an existing file rather than replacing other settings. A Rust-only rebuild with it was verified to relink the game DLL without compiling C++. No engine or SDK files are changed.

### First time only: create the materials and the Terra level

Still with the editor closed, first the weather assets (the plant and leaves materials sway with their wind):

```powershell
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\VoxelTech.uproject" -run=pythonscript -script="$PWD\Tools\assets\setup_weather_assets.py" -unattended -nosplash -nullrhi
```

This creates `Content/Weather/` and exits. Then the materials and the level:

```powershell
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\VoxelTech.uproject" -ExecutePythonScript="$PWD\Tools\assets\setup_editor_assets.py"
```

This opens the editor, creates the assets, and closes it again. The first time, Unreal compiles shaders for ray tracing, which takes a while.

Create the distant-terrain materials as well, with the editor still closed:

```powershell
& "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\VoxelTech.uproject" -run=pythonscript -script="$PWD\Tools\assets\setup_horizon_assets.py" -unattended -nosplash -nullrhi
```

This creates `Content/Horizon/` (the two far terrain materials and their parameter collection) and exits. Run it again after changing `Tools/assets/setup_horizon_assets.py`. The horizon draws land out to 8 km by default (`voxel.Horizon.Distance 8000`), including terrain nobody has explored, because the game builds it from the world generator. Far land sinks below the horizon like on a planet, and the game keeps the tiles it built in `Saved/HorizonCache/`, so a later start reads them from disk. `voxel.Horizon 0` in Unreal's console turns it off, and `voxel.Horizon 1` turns it on. `voxel.Horizon.Distance 0` reaches the whole world; a positive value sets the reach in meters.

## 2. Open the project in Unreal

Double-click `Z:\Dev\VoxelTech\VoxelTech.uproject`.

- If Windows asks which program to use, pick Unreal Engine, or right-click the file, then **Switch Unreal Engine version**, then **5.8**.
- Or: Epic Games Launcher, **Unreal Engine**, **Library**, **My Projects**, VoxelTech.
- The very first launch compiles shaders (10 to 20 minutes). Later launches take under a minute.

## 3. Play and check the connection

1. Click **Play** (green triangle in the toolbar). After a moment the terrain appears and you land at spawn. Walk with **W A S D**, look with the mouse, jump with **Space**. Hold **Left Ctrl** or double-tap **W** to sprint, as in Minecraft: it lasts until you stop going forward or crouch (**Shift**), and the view widens a little while it does. **F5** switches between first person, behind you and in front of you. **Tab** opens your inventory: your picture on the left (drag it to turn) with what you wear under it, the 3x3 crafting grid above your backpack and belt (the hotbar) in the middle, and every item on the right with a search box and the **All**, **Bookmarks** and **History** tabs. Click a stack to send it where it belongs (what you wear goes to the backpack and back), drag it onto another slot or into the crafting grid to move it there, **right click** it to split it, or point at it and press **1** to **9** to put it in that belt slot. The grid's output shows what it makes: click it to craft once, **Shift**+click to craft as many as the grid allows. Point at any item and press **R** for its recipes, **U** for its uses, **A** to bookmark it; a recipe's **+ Put in grid** fills the grid from your backpack (**Shift**+click: as many as you carry). In survival a click on a listed item shows its recipes; in creative it gives you a full stack. **Tab** or **Esc** closes it, and what is left in the grid goes back to your backpack. **Left click** breaks the block you aim at, **right click** places the block in your hand, **1** to **9** or the **mouse wheel** pick the hotbar slot. **Q** drops one of the item in your hand in front of you (**Ctrl+Q** the whole stack); walk over an item to pick it up, and one left on the ground goes away after 5 minutes. **Middle click** picks the block you aim at, as in Minecraft: it selects that block in your belt, or brings it there from your backpack (in creative, a full stack). **E** opens and closes the inventory like **Tab**. **F1** hides the HUD, **F2** saves a screenshot in `Saved/Screenshots`, **F3** shows the frame rate and thread times, **F11** switches between full screen and a window (in the game started by `Tools\play.ps1`; the editor keeps its own F11). **T** or **Enter** opens the chat, **/** opens it for a command: `/help` lists them. You are an operator in your own world, so `/gamemode creative` gives you flying (double-tap **Space**, then **Space** up and **Shift** down) and the creative inventory on **Tab**; `/gamemode survival` takes them away. `/speed 5` makes you walk, run and fly five times faster (1 to 10; `/speed 1` is normal again). `/tp` moves you or another player (`/tp Alex`, `/tp Alex me`, `/tp ~ ~10 ~`), and you come back where you left when you play again. `/seed` tells the seed your world's map grows from, and `/newworld terra <seed>` swaps the whole map for the one another seed grows (a number or any word; leave it out for a random one): every build is lost, and everyone lands at the new spawn once `worldgen --follow` has made it, keeping their inventory and game mode. **Shift+F1** frees the mouse, **Esc** stops playing.
2. Open **Window**, then **Output Log**, and type `LogVoxel` in the search box.
3. You should see `Connected as 0x...`, `Subscribed: ...` and `Terrain ready: ... chunk columns`. A loading screen covers the window until you stand at spawn; if it stays, it says why (for example, run worldgen).

If you see `Connection failed ... Is 'spacetime start' running?`, the server from step 1 is not running. Start it, then press Play again.

## 4. Stop

Close the Unreal Editor, then close the SpacetimeDB window (or press `Ctrl+C` in it). The data stays in `.spacetime-data/` for next time.

## After changing the server code (`spacetimedb/src`)

With the server running, from `Z:\Dev\VoxelTech`:

```powershell
spacetime publish --yes
spacetime generate --lang unrealcpp --uproject-dir . --unreal-module-name VoxelTech --yes
spacetime generate --lang rust --out-dir crates/worldgen/src/module_bindings --module-path ./spacetimedb --yes
```

Then close the editor and reopen the `.uproject`. Unreal offers to rebuild the C++ code: answer **Yes**.

Build and agent details live in `AGENTS.md`.

For loading captures, add `-VoxelPlaytestLoadingFrames` to the `-VoxelPlaytest` command in `AGENTS.md`. It saves five extra screenshots from 0.25 to 5 seconds after spawn staging. The camera tour and other capture options are described in `docs/verification.md`.
