# Project-owned process leases and status. A PID record is never the singleton guard.
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$runtimeRoot = Join-Path $projectRoot 'Saved/Worldgen/Follow'
$managerEntry = Join-Path $PSScriptRoot 'manage.ps1'
$powershellExe = (Get-Command powershell.exe -ErrorAction Stop).Source
$workerExe = Join-Path $projectRoot 'crates/target/release/worldgen.exe'
$pausedPath = Join-Path $runtimeRoot 'paused'
$shutdownPath = Join-Path $runtimeRoot 'shutdown'
$statePath = Join-Path $runtimeRoot 'state.json'
$workerLeasePath = Join-Path $runtimeRoot 'worker.lock'
$supervisorLeasePath = Join-Path $runtimeRoot 'supervisor.lock'
$commandLeasePath = Join-Path $runtimeRoot 'command.lock'

function Initialize-WorldgenRuntime {
    [IO.Directory]::CreateDirectory($runtimeRoot) | Out-Null
}

function Open-WorldgenLease([string]$Path) {
    try { return [IO.File]::Open($Path, 'OpenOrCreate', 'ReadWrite', 'None') }
    catch [IO.IOException] { return $null }
}

function Test-WorldgenLeaseFree([string]$Path) {
    if (-not [IO.File]::Exists($Path)) { return $true }
    $lease = Open-WorldgenLease $Path
    if ($null -eq $lease) { return $false }
    $lease.Dispose()
    return $true
}

function Invoke-WorldgenCommand([scriptblock]$Action) {
    Initialize-WorldgenRuntime
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    $lease = Open-WorldgenLease $commandLeasePath
    while ($null -eq $lease) {
        if ([DateTime]::UtcNow -ge $deadline) { throw 'Another worldgen command is still running.' }
        Start-Sleep -Milliseconds 100
        $lease = Open-WorldgenLease $commandLeasePath
    }
    try { & $Action } finally { $lease.Dispose() }
}

function Read-WorldgenState {
    # Write-WorldgenState swaps the file in with File.Replace, which removes it for a moment: try again then.
    for ($try = 1; ; $try++) {
        if (-not [IO.File]::Exists($statePath)) { return $null }
        try { $stream = [IO.File]::Open($statePath, 'Open', 'Read', ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)); break }
        catch [IO.FileNotFoundException] { if ($try -ge 5) { throw } ; Start-Sleep -Milliseconds 50 }
    }
    $reader = [IO.StreamReader]::new($stream)
    try { return $reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
}

function Write-WorldgenState([string]$Phase, $Worker = $null, $LastExitCode = $null, [string]$LastError = '') {
    $record = @{ Phase = $Phase; SupervisorPid = $PID; WorkerPid = $Worker.Id;
        UpdatedUtc = [DateTime]::UtcNow.ToString('o'); LastExitCode = $LastExitCode; LastError = $LastError }
    $temporary = "$statePath.tmp"
    [IO.File]::WriteAllText($temporary, ($record | ConvertTo-Json -Depth 3))
    if ([IO.File]::Exists($statePath)) { [IO.File]::Replace($temporary, $statePath, [NullString]::Value); return }
    [IO.File]::Move($temporary, $statePath)
}

function Get-WorldgenFollowers {
    return Get-CimInstance Win32_Process -Filter "Name = 'worldgen.exe'" | Where-Object {
        $_.ExecutablePath -ieq $workerExe -and $_.CommandLine -like '*--follow*'
    }
}

function Get-WorldgenPauseMode([bool]$Busy, [bool]$HasWorker) {
    if ($Busy -or $HasWorker) { return 'pausing' }
    return 'paused'
}

function Get-WorldgenMode([bool]$Paused, [bool]$Busy, [bool]$HasWorker, [bool]$Supervisor, $Record) {
    if ($Paused) { return Get-WorldgenPauseMode $Busy $HasWorker }
    if ($Busy) { return 'following' }
    if ($HasWorker) { return 'following' }
    if (-not $Supervisor) { return 'stopped' }
    return Get-WorldgenSupervisorPhase $Record
}

function Get-WorldgenSupervisorPhase($Record) {
    if ($null -eq $Record) { return 'starting' }
    if ($Record.Phase -in @('paused', 'stopped', 'following')) { return 'starting' }
    return $Record.Phase
}

function Get-WorldgenStatus {
    $record = Read-WorldgenState
    $workers = @(Get-WorldgenFollowers)
    $workerIds = @($workers | ForEach-Object { $_.ProcessId })
    $busy = -not (Test-WorldgenLeaseFree $workerLeasePath)
    $supervisor = -not (Test-WorldgenLeaseFree $supervisorLeasePath)
    $paused = [IO.File]::Exists($pausedPath)
    [pscustomobject]@{ Mode = (Get-WorldgenMode $paused $busy ($workers.Count -gt 0) $supervisor $record);
        Paused = $paused; SupervisorRunning = $supervisor; WorkerPids = $workerIds;
        WorkerLeaseHeld = $busy; Project = $projectRoot; Log = (Join-Path $runtimeRoot 'worker.log');
        LastExitCode = $record.LastExitCode; LastError = $record.LastError }
}

function Wait-WorldgenCondition([scriptblock]$Condition, [int]$Seconds, [string]$Failure) {
    $deadline = [DateTime]::UtcNow.AddSeconds($Seconds)
    while (-not (& $Condition)) {
        if ([DateTime]::UtcNow -ge $deadline) { throw $Failure }
        Start-Sleep -Milliseconds 200
    }
}
