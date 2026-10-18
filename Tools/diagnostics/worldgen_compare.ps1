# Why: generation optimizations must preserve every generated section for the same input.
# What: compare frozen before/after executables and definitions, with canonical payload hashes and timings.
# How: snapshot and build each revision, then alternate their real benchmark commands on identical fixtures.
param(
    [Parameter(Mandatory)][ValidateSet('Before', 'After', 'Compare')][string]$Phase,
    [Parameter(Mandatory)][ValidatePattern('^[a-zA-Z0-9][a-zA-Z0-9_-]*$')][string]$Name,
    [string]$Definitions,
    [UInt64]$Seed = 7392935333446433019,
    [ValidateRange(1, 256)][int[]]$Threads = @(1, 4, 8, 16, 28),
    [ValidateRange(1, 100)][int]$Samples = 5,
    [ValidateRange(1, 4096)][int]$Columns = 16,
    [ValidatePattern('^-?\d+,-?\d+$')][string[]]$At = @('0,0'),
    [ValidateRange(1, 20)][int]$Rounds = 3
)

$ErrorActionPreference = 'Stop'
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$runs = Join-Path $project 'Saved/Diagnostics/Worldgen'
$run = [IO.Path]::GetFullPath((Join-Path $runs $Name))
if (-not $run.StartsWith($runs + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'The named run must stay under Saved/Diagnostics/Worldgen.'
}

function Copy-Snapshot([string]$Source, [string]$Destination) {
    $entry = Get-Item -LiteralPath $Source
    if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) { return }
    if (-not $entry.PSIsContainer) {
        Copy-Item -LiteralPath $Source -Destination $Destination
        return
    }
    [void][IO.Directory]::CreateDirectory($Destination)
    foreach ($child in Get-ChildItem -LiteralPath $Source -Force) {
        if ($child.PSIsContainer -and $child.Name -eq 'target') { continue }
        Copy-Snapshot $child.FullName (Join-Path $Destination $child.Name)
    }
}

function Invoke-Logged([string]$File, [string[]]$Arguments, [string]$Log) {
    # Windows PowerShell can wrap successful native stderr as error records.
    $ErrorActionPreference = 'Continue'
    & $File @Arguments *> $Log
    if ($LASTEXITCODE -ne 0) { throw "Command failed with exit ${LASTEXITCODE}: $File. See $Log" }
}

function Get-DefinitionHashes([string]$Directory) {
    $prefix = $Directory.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    $hashes = [ordered]@{}
    foreach ($file in Get-ChildItem -LiteralPath $Directory -Recurse -File | Sort-Object FullName) {
        $relative = $file.FullName.Substring($prefix.Length).Replace('\', '/')
        $hashes[$relative] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
    }
    return $hashes
}

function Assert-FrozenDefinitions {
    $actual = Get-DefinitionHashes (Join-Path $run 'before-source/definitions')
    $expected = Get-Content -LiteralPath (Join-Path $run 'definitions.json') -Raw | ConvertFrom-Json
    if ($actual.Count -ne @($expected.PSObject.Properties).Count) { throw 'Frozen definition file count changed.' }
    foreach ($path in $actual.Keys) {
        if ($actual[$path] -ne $expected.$path) { throw "Frozen definition changed: $path" }
    }
}

function Build-Snapshot([string]$Side) {
    $snapshot = Join-Path $run "$Side-source"
    if (Test-Path -LiteralPath $snapshot) { throw "Snapshot already exists: $snapshot" }
    [void][IO.Directory]::CreateDirectory($snapshot)
    Copy-Snapshot (Join-Path $project 'crates') (Join-Path $snapshot 'crates')
    Copy-Snapshot (Join-Path $project 'spacetimedb') (Join-Path $snapshot 'spacetimedb')
    $definitionSource = if ($Side -eq 'before') {
        if ($Definitions) { [IO.Path]::GetFullPath($Definitions) } else { Join-Path $project 'definitions' }
    } else { Join-Path $run 'before-source/definitions' }
    Copy-Snapshot $definitionSource (Join-Path $snapshot 'definitions')
    Write-Output "Source snapshot ready: $snapshot"
    $target = Join-Path $run "build-$Side"
    Invoke-Logged 'cargo' @('build', '--release', '--manifest-path', (Join-Path $snapshot 'crates/Cargo.toml'), '--target-dir', $target, '-p', 'worldgen', '--no-default-features', '--bin', 'worldgen-benchmark') (Join-Path $run "build-$Side.log")
    $binary = Join-Path $run "$Side.exe"
    Copy-Item -LiteralPath (Join-Path $target 'release/worldgen-benchmark.exe') -Destination $binary
    (Get-FileHash -LiteralPath $binary -Algorithm SHA256).Hash | Set-Content -LiteralPath (Join-Path $run "$Side.sha256")
    Write-Output "Built frozen $Side executable: $binary"
}

if ($Phase -eq 'Before') {
    if (Test-Path -LiteralPath $run) { throw "Run already exists; choose a new name: $run" }
    [void][IO.Directory]::CreateDirectory($run)
    [ordered]@{ Seed = $Seed.ToString(); Threads = $Threads; Samples = $Samples; Columns = $Columns; At = $At; Rounds = $Rounds } |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'fixture.json')
    Build-Snapshot 'before'
    Get-DefinitionHashes (Join-Path $run 'before-source/definitions') | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'definitions.json')
    exit 0
}

Assert-FrozenDefinitions
if ($Phase -eq 'After') {
    Build-Snapshot 'after'
    exit 0
}

$fixture = Get-Content -LiteralPath (Join-Path $run 'fixture.json') -Raw | ConvertFrom-Json
$output = Join-Path $run 'comparison'
if (Test-Path -LiteralPath $output) { throw "Comparison already exists: $output" }
[void][IO.Directory]::CreateDirectory($output)
foreach ($side in 'before', 'after') {
    $binary = Join-Path $run "$side.exe"
    $expected = (Get-Content -LiteralPath (Join-Path $run "$side.sha256") -Raw).Trim()
    if ((Get-FileHash -LiteralPath $binary -Algorithm SHA256).Hash -ne $expected) { throw "Frozen $side executable changed." }
}

$reports = [Collections.Generic.List[object]]::new()
$canonicalHash = $null
foreach ($workerCount in $fixture.Threads) {
    for ($round = 1; $round -le $fixture.Rounds; $round++) {
        foreach ($side in 'before', 'after') {
            $path = Join-Path $output "${side}_${workerCount}_${round}.bin"
            $arguments = @('--definitions', (Join-Path $run 'before-source/definitions'), '--seed', $fixture.Seed, '--threads', $workerCount, '--samples', $fixture.Samples, '--columns', $fixture.Columns, '--output', $path)
            foreach ($center in $fixture.At) { $arguments += @('--at', $center) }
            Invoke-Logged (Join-Path $run "$side.exe") $arguments (Join-Path $output "${side}_${workerCount}_${round}.log")
            $report = Get-Content -LiteralPath ([IO.Path]::ChangeExtension($path, 'json')) -Raw | ConvertFrom-Json
            if ($report.schema_version -ne 1 -or $report.median_generation_ms -le 0) { throw "Invalid benchmark timing report: $path" }
            $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
            $reports.Add([pscustomobject]@{ Side = $side; Threads = $workerCount; Round = $round; SHA256 = $hash; Report = $report })
            $reports | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $output 'reports.json')
            if ($null -eq $canonicalHash) { $canonicalHash = $hash }
            if ($hash -ne $canonicalHash) { throw "Generated payload differs: $side, $workerCount threads, round $round. Evidence: $path" }
        }
    }
}

function Get-Median($Values) {
    $ordered = @($Values | Sort-Object)
    if ($ordered.Count -eq 0) { throw 'Cannot calculate a median without samples.' }
    $middle = [int][Math]::Floor($ordered.Count / 2)
    if ($ordered.Count % 2) { return [double]$ordered[$middle] }
    return ([double]$ordered[$middle - 1] + [double]$ordered[$middle]) / 2
}

$summary = foreach ($workerCount in $fixture.Threads) {
    $before = Get-Median @($reports | Where-Object { $_.Threads -eq $workerCount -and $_.Side -eq 'before' } | ForEach-Object { $_.Report.median_generation_ms })
    $after = Get-Median @($reports | Where-Object { $_.Threads -eq $workerCount -and $_.Side -eq 'after' } | ForEach-Object { $_.Report.median_generation_ms })
    [pscustomobject]@{ Threads = $workerCount; BeforeMs = $before; AfterMs = $after; Speedup = $before / $after; SHA256 = $canonicalHash }
}
$summary | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'summary.json')
$summary | Format-Table Threads, BeforeMs, AfterMs, Speedup -AutoSize
Write-Output "Benchmark reports: $output"

