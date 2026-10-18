# Runs the accepted storage comparison against fresh disposable databases, never the live world.
param(
    [Parameter(Mandatory)][ValidatePattern('^[a-zA-Z0-9][a-zA-Z0-9_-]*$')][string]$Name,
    [ValidateSet('Build', 'Run', 'All')][string]$Phase = 'All',
    [switch]$Resume,
    [ValidatePattern('^[a-zA-Z0-9][a-zA-Z0-9_-]*$')][string]$Repeat,
    [switch]$ReverseOrder,
    [string]$CandidateBinary,
    [ValidateRange(1, 20)][int]$Rounds = 7
)
$ErrorActionPreference = 'Stop'
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$run = Join-Path $project "Saved/Diagnostics/Worldgen/$Name"
$artifacts = Join-Path $run 'storage'
$output = $artifacts
if ($Repeat) {
    if ($Phase -ne 'Run') { throw '-Repeat requires -Phase Run and reuses frozen artifacts.' }
    $output = Join-Path $artifacts $Repeat
    if (-not $Resume -and (Test-Path -LiteralPath $output)) { throw "Repeat output already exists: $output" }
}
if ($CandidateBinary -and ($Phase -ne 'Run' -or -not $Repeat)) { throw '-CandidateBinary requires -Phase Run -Repeat.' }
if ($Phase -ne 'Run' -and (Test-Path -LiteralPath $output)) { throw "Storage evidence already exists: $output" }
if ($Phase -eq 'Run' -and -not $Resume -and (Test-Path -LiteralPath (Join-Path $output 'run-before.log'))) { throw 'Storage run already started; use -Resume to retain completed measurements.' }
[void][IO.Directory]::CreateDirectory($output)

function Invoke-Logged([string]$File, [string[]]$Arguments, [string]$Log) {
    $ErrorActionPreference = 'Continue'
    & $File @Arguments *> $Log
    if ($LASTEXITCODE -ne 0) { throw "Command failed with exit ${LASTEXITCODE}: $File. See $Log" }
}

$fixture = Get-Content -LiteralPath (Join-Path $run 'fixture.json') -Raw | ConvertFrom-Json
$records = [Collections.Generic.List[object]]::new()
$unique = [Guid]::NewGuid().ToString('N').Substring(0, 12)
if ($Phase -eq 'Run') {
    $metadata = if ($Repeat -and -not $Resume) { Join-Path $artifacts 'databases.json' } else { Join-Path $output 'databases.json' }
    foreach ($record in (Get-Content -LiteralPath $metadata -Raw | ConvertFrom-Json)) {
        if ($Repeat -and -not $Resume) { $record.Database = "voxeltech-bench-$unique-$($record.Side)" }
        if ($CandidateBinary -and $record.Side -eq 'after') {
            $candidate = [IO.Path]::GetFullPath($CandidateBinary)
            if ($Resume) {
                $recordedPath = [IO.Path]::GetFullPath($record.BinaryPath)
                if (-not $candidate.Equals($recordedPath, [StringComparison]::OrdinalIgnoreCase) -or
                    (Get-FileHash -LiteralPath $candidate).Hash -ne $record.BinarySHA256) {
                    throw 'The resume candidate differs from the recorded executable.'
                }
            } else {
                $record | Add-Member -NotePropertyName BinaryPath -NotePropertyValue $candidate
                $record.BinarySHA256 = (Get-FileHash -LiteralPath $candidate).Hash
            }
        }
        $records.Add($record)
    }
    if ($Repeat -and -not $Resume) { $records | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'databases.json') }
}
$order = if ($ReverseOrder) { @('after', 'before') } else { @('before', 'after') }
foreach ($side in $order) {
    if ($Phase -ne 'Run') {
    $source = Join-Path $run "$side-source"
    $target = Join-Path $run "build-$side"
    Invoke-Logged 'cargo' @('build', '--release', '--manifest-path', (Join-Path $source 'crates/Cargo.toml'), '--target-dir', $target, '-p', 'worldgen', '--bin', 'worldgen') (Join-Path $output "build-$side-cli.log")
    $binary = Join-Path $output "$side.exe"
    Copy-Item -LiteralPath (Join-Path $target 'release/worldgen.exe') -Destination $binary
    $serverTarget = Join-Path $run "server-build-$side"
    Invoke-Logged 'cargo' @('build', '--release', '--target', 'wasm32-unknown-unknown', '--manifest-path', (Join-Path $source 'spacetimedb/Cargo.toml'), '--target-dir', $serverTarget) (Join-Path $output "build-$side-server.log")
    $wasm = Join-Path $output "$side.wasm"
    Copy-Item -LiteralPath (Join-Path $serverTarget 'wasm32-unknown-unknown/release/voxeltech.wasm') -Destination $wasm
    $database = "voxeltech-bench-$unique-$side"
    $record = [pscustomobject]@{ Side = $side; Database = $database; BinarySHA256 = (Get-FileHash $binary).Hash; WasmSHA256 = (Get-FileHash $wasm).Hash }
    $records.Add($record)
    $records | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'databases.json')
    Write-Output "Built frozen $side CLI and server module."
    }
    if ($Phase -eq 'Build') { continue }
    $record = $records | Where-Object { $_.Side -eq $side }
    $database = $record.Database
    if ($database -notmatch "^voxeltech-bench-[0-9a-f]{12}-$side`$") { throw 'Refusing a database outside this disposable benchmark naming contract.' }
    $binary = Join-Path $artifacts "$side.exe"
    if ($record.BinaryPath) { $binary = $record.BinaryPath }
    $wasm = Join-Path $artifacts "$side.wasm"
    if ((Get-FileHash $binary).Hash -ne $record.BinarySHA256 -or (Get-FileHash $wasm).Hash -ne $record.WasmSHA256) { throw 'A frozen executable changed before publishing.' }
    $validation = Join-Path $output "validation-$side.json"
    $validationLog = Join-Path $output "validation-$side.log"
    if (-not (Test-Path -LiteralPath $validation) -and (Test-Path -LiteralPath $validationLog)) {
        throw "Interrupted validation requires a fresh disposable fixture: $side"
    }
    $completed = Test-Path -LiteralPath (Join-Path $output "$side.csv")
    if ($completed -and -not $Resume) { throw "Completed measurements already exist: $side" }
    if (-not $completed) {
    if (Test-Path -LiteralPath (Join-Path $output "run-$side.log")) { throw "Incomplete prior measurement requires a fresh database: $side" }
    Invoke-Logged 'spacetime' @('publish', '--no-config', '--server', 'http://127.0.0.1:3000', '--bin-path', $wasm, '--delete-data=never', '--yes', $database) (Join-Path $output "publish-$side.log")
    $ErrorActionPreference = 'Continue'
    $worldJson = & spacetime sql --no-config --server http://127.0.0.1:3000 --format json $database 'SELECT * FROM world'
    $sqlExit = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($sqlExit -ne 0) { throw "Could not inspect disposable world: $database" }
    $tables = $worldJson | ConvertFrom-Json
    $worldId = $tables[0].rows[0][0]
    Invoke-Logged 'spacetime' @('call', '--no-config', '--server', 'http://127.0.0.1:3000', $database, 'set_world_seed', "$worldId", $fixture.Seed) (Join-Path $output "seed-$side.log")
    $cwd = Join-Path $output "$side-cwd"
    [void][IO.Directory]::CreateDirectory($cwd)
    Push-Location $cwd
    try {
        Invoke-Logged $binary @('--benchmark-storage', '--server', 'http://127.0.0.1:3000', '--database', $database, '--output', (Join-Path $output "$side.csv"), '--rounds', "$Rounds") (Join-Path $output "run-$side.log")
    } finally { Pop-Location }
    } else { Write-Output "Retaining completed $side measurements for $database" }
    if (Test-Path -LiteralPath $validation) {
        $checks = Get-Content -LiteralPath $validation -Raw | ConvertFrom-Json
        $expectedChecks = @('owner enforced', 'stale seed refused', 'invalid palette refused', 'malformed length refused', 'later failure rolls back earlier section', 'outside world refused', 'edited bytes and row ID preserved')
        if ($checks.Count -ne 7 -or (($checks.check | Sort-Object) -join '|') -ne (($expectedChecks | Sort-Object) -join '|')) {
            throw "Incomplete saved validation evidence: $validation"
        }
        Write-Output "Retaining completed $side validation without database calls."
    } else {
        Invoke-Logged 'python' @((Join-Path $PSScriptRoot 'worldgen_validate.py'), '--database', $database, '--output', $validation) $validationLog
    }
    if ((Get-FileHash $binary).Hash -ne $record.BinarySHA256 -or (Get-FileHash $wasm).Hash -ne $record.WasmSHA256) { throw 'A frozen executable changed.' }
    Write-Output "Completed $side storage run: $database"
}
if ($Phase -eq 'Build') { exit 0 }
$beforeHash = (Get-FileHash -LiteralPath (Join-Path $output 'before.bin')).Hash
$afterHash = (Get-FileHash -LiteralPath (Join-Path $output 'after.bin')).Hash
if ($beforeHash -ne $afterHash) { throw 'Stored canonical section payload differs.' }
function Get-Median($Values) {
    $valuesSorted = @($Values | Sort-Object)
    $middle = [int][Math]::Floor($valuesSorted.Count / 2)
    if ($valuesSorted.Count % 2) { return [double]$valuesSorted[$middle] }
    return ([double]$valuesSorted[$middle - 1] + [double]$valuesSorted[$middle]) / 2
}
$beforeMs = Get-Median @(Import-Csv (Join-Path $output 'before.csv') | ForEach-Object { [double]::Parse($_.elapsed_ms, [Globalization.CultureInfo]::InvariantCulture) })
$afterMs = Get-Median @(Import-Csv (Join-Path $output 'after.csv') | ForEach-Object { [double]::Parse($_.elapsed_ms, [Globalization.CultureInfo]::InvariantCulture) })
$summary = [pscustomobject]@{ BeforeMedianMs = $beforeMs; AfterMedianMs = $afterMs; Speedup = $beforeMs / $afterMs; PayloadSHA256 = $beforeHash; Databases = $records }
$summary | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'summary.json')
$summary | Format-List BeforeMedianMs, AfterMedianMs, Speedup, PayloadSHA256
