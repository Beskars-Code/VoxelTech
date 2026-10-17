# Captures the player hovering above a spot of each biome, looking down at the land and the far
# horizon, to judge the terrain look away from spawn. Needs the database server and `worldgen --follow`
# running, so the land loads under the teleported player.
#
#   powershell -File Tools\biome_views.ps1 -Biomes "Snowy Peaks","Forest" -Prefix blocky
#
# One `worldview --find` call finds every biome, then one game run takes every view as a shot (screenshots only, no
# frame timing). It starts where the last run left the player, puts them (an operator) in creative mode and takes
# off; each shot teleports them -Height blocks above the ground at its biome, waits until the move has come back and
# they have landed (at least -ShotSettle seconds, so the land around loads and the /tp reply fades from the chat),
# looks down and saves Saved\Screenshots\Captures\<Prefix>\<Prefix>_<biome>.png. The log is Saved\Logs\Capture_<Prefix>.log.
# A last shot takes the player back to spawn and puts the game mode back to survival.
param(
    [string[]]$Biomes = @('Snowy Peaks', 'Forest', 'Badlands', 'Jungle', 'Desert', 'Taiga'),
    [string]$Prefix = 'biome',
    [string]$Seed = '',
    [int]$Height = 60,
    [int]$ShotSettle = 12
)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
# powershell -File passes -Biomes "A","B" as the one string "A,B".
$Biomes = @($Biomes -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if (-not $Seed) {
    $Seed = (spacetime sql --server local voxeltech "SELECT seed FROM world" | Select-Object -Last 1).Trim()
    if ($LASTEXITCODE -ne 0 -or $Seed -notmatch '^\d+$') { throw "Cannot read the world seed from the local database: $Seed" }
}
$finds = @($Biomes | ForEach-Object { '--find'; $_ })
# It fails when a biome is missing, after printing a line for every one: those are skipped below.
$lines = & { $ErrorActionPreference = 'Continue'; cargo run -q --release --manifest-path "$project\crates\Cargo.toml" -p worldview -- --seed $Seed @finds }
$shots = @()
foreach ($biome in $Biomes) {
    $line = $lines | Where-Object { $_.StartsWith("$biome ") -or $_.StartsWith("${biome}:") } | Select-Object -First 1
    if ($line -notmatch '^.+? at (-?\d+), (-?\d+): ground (-?\d+)') { Write-Output "== $biome skipped: $line"; continue }
    $x, $z, $y = [int]$Matches[1], [int]$Matches[2], ([int]$Matches[3] + $Height)
    Write-Output "== $biome at $x, $y, $z"
    $shots += ($biome.ToLower() -replace '[^a-z0-9]+', '_') + " 12:00 - /tp me $x $y $z"
}
if (-not $shots) { exit 1 }
# Back to spawn, as a playtest leaves the player, just above the ground there (worldview --column). Survival turns
# flying off, so it comes after the last hover.
$spawn = (spacetime sql --server local voxeltech "SELECT x, z FROM world_spawn" | Select-Object -Last 1) -split '\|' | ForEach-Object { [int]$_.Trim() }
$column = cargo run -q --release --manifest-path "$project\crates\Cargo.toml" -p worldview -- --seed $Seed --column "$($spawn[0]),$($spawn[1])"
if ($column -notmatch 'first air y=(-?\d+)') { throw "Cannot read the ground at spawn: $column" }
$shots += "restore 12:00 - /tp me $($spawn[0] + 0.5) $([int]$Matches[1] + 1) $($spawn[1] + 0.5)|/gamemode survival"
# -VoxelPlaytestResume skips the teleport to spawn at start (and the wait for its reply): the settle there only covers
# creative mode's answer and the take-off (about 2.3 s). The time limit leaves room for one database snapshot, which
# holds every move for minutes (a shot waits up to 180 s for its move, then is skipped).
& "$PSScriptRoot\playtest_capture.ps1" -Name $Prefix -Settle 3 -Chat '/gamemode creative' -Shots ($shots -join ';') `
    -TimeoutSeconds (240 + 20 * $shots.Count) `
    -Options "-unattended -VoxelPlaytestResume -VoxelPlaytestFly -VoxelPlaytestLook=-35 -VoxelPlaytestView=behind -VoxelPlaytestShotSettle=$ShotSettle"
Remove-Item -LiteralPath (Join-Path $project "Saved\Screenshots\Captures\$Prefix\${Prefix}_restore.png") -ErrorAction SilentlyContinue
