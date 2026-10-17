# Starts a play session in one command: the database server and worldgen --follow, each in its own minimized
# window and only when not already running, then the game in a window. worldgen starts again by itself if it
# stops; Ctrl+C or closing its window stops it for good. Closing the server's window stops the database.
#
#   powershell -File Z:\Dev\VoxelTech\Tools\play.ps1           (the game in its own window)
#   powershell -File Z:\Dev\VoxelTech\Tools\play.ps1 -Editor   (the Unreal Editor instead: click Play there)
#   powershell -File Z:\Dev\VoxelTech\Tools\play.ps1 -Preset performance   (frame rate on screen, no frame cap)
# Presets are Tools\presets\<name>.txt (default, performance, light). The game also takes agents' actions
# (Tools\game.ps1), so an agent can show you something in it when you ask.
param([switch]$Editor, [string]$Preset = "default")

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$unreal = "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"

function Test-Server {
    $client = [System.Net.Sockets.TcpClient]::new()
    try { return $client.ConnectAsync('127.0.0.1', 3000).Wait(500) } catch { return $false } finally { $client.Dispose() }
}

# Single quotes only: Start-Process passes the command unquoted, so double quotes would be lost.
function Start-Window([string]$Title, [string]$Command) {
    Start-Process powershell -WorkingDirectory $project -WindowStyle Minimized `
        -ArgumentList '-NoExit', '-Command', "`$Host.UI.RawUI.WindowTitle = '$Title'; $Command"
}

if (Test-Server) { Write-Output "Server: already running" }
else {
    Start-Window 'VoxelTech server' 'spacetime start --data-dir .spacetime-data --listen-addr 127.0.0.1:3000'
    $deadline = (Get-Date).AddSeconds(60)
    while (-not (Test-Server)) {
        if ((Get-Date) -gt $deadline) { Write-Output "Server: no answer on 127.0.0.1:3000 after 60 s, see its window"; exit 1 }
        Start-Sleep -Milliseconds 500
    }
    Write-Output "Server: started"
}

# The port opens before the database has loaded; until then the game gets "500 Internal Server Error". Loading
# reads the last snapshot (many small files) and replays the changes since, minutes for a big world after a crash.
function Test-Database {
    try { return (Invoke-WebRequest -UseBasicParsing -TimeoutSec 5 'http://127.0.0.1:3000/v1/database/voxeltech/schema?version=9').StatusCode -eq 200 }
    catch { return $false }
}
if (-not (Test-Database)) {
    Write-Output "Database: loading, this can take several minutes after a crash (progress in the server's window)..."
    while (-not (Test-Database)) { Start-Sleep -Seconds 5 }
    Write-Output "Database: ready"
}

# Another worldgen run (an extension, a rebuild) writes the world too, so follow waits until it ends.
$loop = Get-CimInstance Win32_Process -Filter "Name = 'powershell.exe'" | Where-Object { $_.CommandLine -like '*VoxelTech worldgen*' }
$worldgen = Get-CimInstance Win32_Process -Filter "Name = 'worldgen.exe'"
if ($loop -or ($worldgen | Where-Object { $_.CommandLine -like '*--follow*' })) { Write-Output "worldgen --follow: already running" }
elseif ($worldgen) { Write-Output "worldgen --follow: not started, another worldgen run is writing the world; run this again once it ends" }
else {
    Start-Window 'VoxelTech worldgen' ('while ($true) { cargo run -q --release --manifest-path crates/Cargo.toml -p worldgen -- --follow; ' +
        'Write-Host ''worldgen stopped, starting it again in 10 s (Ctrl+C stops it)''; Start-Sleep 10 }')
    Write-Output "worldgen --follow: started"
}

# A build writing the game's DLL fails, or loads half written, if the game opens it meanwhile.
while (Get-CimInstance Win32_Process -Filter "Name = 'dotnet.exe'" | Where-Object { $_.CommandLine -like '*UnrealBuildTool*' }) {
    Write-Output "Waiting for a build to finish..."
    Start-Sleep -Seconds 5
}

# A capture, or Tools\hold_capture_lock.ps1 during a publish, a rebuild or a build, holds this mutex. Only look:
# take it and let go at once, so playing never holds it.
function Test-CaptureRunning {
    $mutex = [System.Threading.Mutex]::new($false, 'Local\VoxelTech.PlaytestCapture')
    try { $free = $mutex.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $free = $true }
    if ($free) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
    return -not $free
}
while (Test-CaptureRunning) {
    Write-Output "Waiting for a capture to finish..."
    Start-Sleep -Seconds 5
}

$arguments = @("`"$project\VoxelTech.uproject`"", '-VoxelDevControl')
if (-not $Editor) { $arguments += '-game', '-windowed', '-ResX=1920', '-ResY=1080' }
$commands = & (Join-Path $PSScriptRoot 'presets/read_preset.ps1') -Name $Preset
if ($commands) { $arguments += "-ExecCmds=`"$commands`"" }
Start-Process $unreal -ArgumentList $arguments
Write-Output $(if ($Editor) { "Editor: opening, click Play once it is up" } else { "Game: opening" })
