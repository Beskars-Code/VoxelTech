# Project VoxelTech

Multiplayer game: Unreal Engine 5.6 C++ client + SpacetimeDB 2.12 server module (Rust).
The owner is new to Unreal. Explain Unreal-specific steps and say plainly when they must click something in the editor.

## Layout

| Path | What |
|---|---|
| `VoxelTech.uproject` | Unreal project (engine 5.6, C++ module `VoxelTech`) |
| `Source/VoxelTech/Public`, `Private` | Game C++ code, one folder per concern (`Connection/`, ...) |
| `Source/VoxelTech/*/ModuleBindings/` | **Generated** by `spacetime generate`. Never edit by hand. |
| `Source/VoxelTech/VoxelTech.cpp`, `.h` | Module entry, also written by `spacetime generate` |
| `Plugins/SpacetimeDbSdk/` | Vendored SpacetimeDB Unreal SDK, tag `v2.12.0` (commit 2f8905d). Never edit. |
| `spacetimedb/` | Server module (Rust). Read `spacetimedb/AGENTS.md` before changing it. |
| `spacetime.json` | CLI config: `local` server, database `voxeltech` |
| `Config/DefaultGame.ini` | Server URI and database name for the client |

The client connects in `UVoxelConnectionSubsystem` (a game instance subsystem), which starts with the game and auto-ticks the connection. Gameplay code gets the connection with `GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection()`.

## Toolchain (all on Z: except the Windows SDK)

- Engine: `Z:\Program Files\Epic Games\UE_5.6`
- Compiler: VS 2022 Build Tools at `Z:\VisualStudio\BuildTools2022` (MSVC 14.38, Windows SDK 10.0.22621). No Visual Studio IDE.
- Rust: `RUSTUP_HOME=Z:\Dev\Tools\rustup`, `CARGO_HOME=Z:\Dev\Tools\cargo`, target `wasm32-unknown-unknown`
- SpacetimeDB CLI: `spacetime` (2.12.0), in `%LOCALAPPDATA%\SpacetimeDB`

## Commands (PowerShell, from the project root)

```powershell
# 1. Local database server (keep it running; data stays in .spacetime-data/)
spacetime start --data-dir .spacetime-data --listen-addr 127.0.0.1:3000

# 2. After changing spacetimedb/src: publish, then regenerate the client bindings
spacetime publish --yes
spacetime generate --lang unrealcpp --uproject-dir . --unreal-module-name VoxelTech --yes

# 3. Build the editor target (close the Unreal Editor first, or use Live Coding with Ctrl+Alt+F11)
& "Z:\Program Files\Epic Games\UE_5.6\Engine\Build\BatchFiles\Build.bat" VoxelTechEditor Win64 Development -Project="$PWD\VoxelTech.uproject" -WaitMutex

# 4. Open the editor
& "Z:\Program Files\Epic Games\UE_5.6\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\VoxelTech.uproject"

# Server logs and data (`spacetime sql` connects as its own client, so the CLI shows up as an online player)
spacetime logs --server local voxeltech
spacetime sql --server local voxeltech "SELECT * FROM player"

# Headless smoke check: the game must log "Connected as" and "Subscribed:" (LogVoxelConnection) in Saved/Logs/VoxelTech.log
& "Z:\Program Files\Epic Games\UE_5.6\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\VoxelTech.uproject" -game -nullrhi -unattended -nosplash -nosound -log
```

A schema change that breaks existing rows needs `spacetime publish --delete-data --yes` (wipes the local database). Ask before running it.

## Rules

- Change the schema in `spacetimedb/src`, publish, regenerate, then build. Bindings and the published module must stay in sync.
- Write the server as the authority: clients call reducers, reducers validate using `ctx.sender()`. Never trust identity or game state sent by a client.
- Client logs use the `LogVoxelConnection` category; the editor log is in `Saved/Logs/VoxelTech.log`.
- Upgrading Unreal: wait until SpacetimeDB's Unreal SDK lists the new engine version, then update the plugin to the matching release tag together with the CLI.
