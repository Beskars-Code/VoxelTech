# Captures the player hovering above a spot of each biome, looking down at the land and the far
# horizon, to judge the terrain look away from spawn. Needs the database server and `worldgen --follow`
# running, so the land loads under the teleported player.
#
#   powershell -File Tools\biome_views.ps1 -Biomes "Snowy Peaks","Forest" -Prefix blocky
#
# Each capture finds the biome with `worldview --find`, puts the playtest player (an operator) in
# creative mode, teleports it -Height blocks above the ground there, hovers, looks down and saves
# Saved\Screenshots\<Prefix>_<biome>.png with its log in Saved\Logs\Capture_<Prefix>_<biome>.log.
# A last short capture puts the game mode back to survival; a playtest always starts at spawn anyway.
param(
    [string[]]$Biomes = @('Snowy Peaks', 'Forest', 'Badlands', 'Jungle', 'Desert', 'Taiga'),
    [string]$Prefix = 'biome',
    [string]$Seed = '',
    [int]$Height = 60,
    [int]$Settle = 30
)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
if (-not $Seed) {
    $Seed = (spacetime sql --server local voxeltech "SELECT seed FROM world" | Select-Object -Last 1).Trim()
    if ($LASTEXITCODE -ne 0 -or $Seed -notmatch '^\d+$') { throw "Cannot read the world seed from the local database: $Seed" }
}
$spots = @()
foreach ($biome in $Biomes) {
    $line = (cargo run -q --release --manifest-path "$project\crates\Cargo.toml" -p worldview -- --seed $Seed --find $biome) | Select-Object -Last 1
    if ($LASTEXITCODE -ne 0 -or $line -notmatch 'at (-?\d+), (-?\d+): ground (-?\d+)') { Write-Output "== $biome skipped: $line"; continue }
    $spots += [pscustomobject]@{ Biome = $biome; X = [int]$Matches[1]; Z = [int]$Matches[2]; Y = [int]$Matches[3] + $Height }
}
foreach ($spot in $spots) {
    $name = "${Prefix}_" + ($spot.Biome.ToLower() -replace '[^a-z0-9]+', '_')
    Write-Output "== $($spot.Biome) at $($spot.X), $($spot.Y), $($spot.Z)"
    & "$PSScriptRoot\playtest_capture.ps1" -Name $name -Chat "/gamemode creative|/tp me $($spot.X) $($spot.Y) $($spot.Z)" -Settle $Settle `
        -Options "-unattended -VoxelPlaytestFly -VoxelPlaytestLook=-35 -VoxelPlaytestView=behind"
}
if ($spots.Count -gt 0) {
    # Survival turns flying off, so it must not share a capture with a hover.
    & "$PSScriptRoot\playtest_capture.ps1" -Name "${Prefix}_restore" -Chat "/gamemode survival" -Settle 1 -Options "-unattended"
}
