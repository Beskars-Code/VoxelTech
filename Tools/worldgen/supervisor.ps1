# Owns one direct native worker; no console-title or machine-wide name matching.
function Build-WorldgenWorker {
    Write-WorldgenState 'building'
    $cargoExe = (Get-Command cargo.exe -ErrorAction Stop).Source
    $arguments = 'build -q --release --manifest-path "{0}" -p worldgen --bin worldgen' -f (Join-Path $projectRoot 'crates/Cargo.toml')
    $build = Start-Process -FilePath $cargoExe -ArgumentList $arguments -WorkingDirectory $projectRoot -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $runtimeRoot 'build.log') -RedirectStandardError (Join-Path $runtimeRoot 'build-error.log')
    $null = $build.Handle
    $build.WaitForExit()
    $exitCode = $build.ExitCode
    $build.Dispose()
    if ($exitCode -ne 0) { throw "worldgen build failed ($exitCode), see Saved/Worldgen/Follow/build-error.log" }
}

function Start-WorldgenWorker {
    Invoke-WorldgenCommand {
        if ([IO.File]::Exists($pausedPath)) { return }
        if ([IO.File]::Exists($shutdownPath)) { return }
        $script:activeWorker = Start-Process -FilePath $workerExe -ArgumentList '--follow' -WorkingDirectory $projectRoot `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $runtimeRoot 'worker.log') `
            -RedirectStandardError (Join-Path $runtimeRoot 'worker-error.log')
        $null = $script:activeWorker.Handle
        Write-WorldgenState 'following' $script:activeWorker
    }
}

function Wait-WorldgenWorker {
    if ($null -eq $script:activeWorker) { return }
    try {
        $script:activeWorker.WaitForExit()
        Write-WorldgenState 'retrying' $null $script:activeWorker.ExitCode
    } finally { $script:activeWorker.Dispose(); $script:activeWorker = $null }
}

function Wait-WorldgenRetry {
    $deadline = [DateTime]::UtcNow.AddSeconds(10)
    while ([DateTime]::UtcNow -lt $deadline) {
        if ([IO.File]::Exists($pausedPath)) { return }
        if ([IO.File]::Exists($shutdownPath)) { return }
        Start-Sleep -Milliseconds 200
    }
}

function Invoke-WorldgenCycle {
    if ([IO.File]::Exists($pausedPath)) { Write-WorldgenState 'paused'; Start-Sleep -Seconds 1; return }
    if (-not (Test-WorldgenLeaseFree $workerLeasePath)) { Write-WorldgenState 'following'; Start-Sleep -Seconds 1; return }
    try {
        Build-WorldgenWorker
        Start-WorldgenWorker
    } catch {
        Write-WorldgenState 'retrying' -LastError $_.Exception.Message
    }
    Wait-WorldgenWorker
    Wait-WorldgenRetry
}

function Invoke-WorldgenSupervisor {
    Initialize-WorldgenRuntime
    $lease = Open-WorldgenLease $supervisorLeasePath
    if ($null -eq $lease) { return }
    try {
        Write-WorldgenState 'starting'
        while (-not [IO.File]::Exists($shutdownPath)) { Invoke-WorldgenCycle }
        Write-WorldgenState 'stopped'
    } finally { $lease.Dispose() }
}

function Start-WorldgenManager {
    Invoke-WorldgenCommand {
        if (-not (Test-WorldgenLeaseFree $supervisorLeasePath)) { return }
        [IO.File]::Delete($shutdownPath)
        Start-WorldgenHost
        Wait-WorldgenCondition { -not (Test-WorldgenLeaseFree $supervisorLeasePath) } 10 'The worldgen manager did not start; see Saved/Worldgen/Follow/manager-error.log.'
    }
}

function Pause-WorldgenManager([int]$WaitSeconds) {
    Invoke-WorldgenCommand { [IO.File]::WriteAllText($pausedPath, 'Paused until an explicit resume.') }
    Wait-WorldgenCondition { (Get-WorldgenStatus).Mode -eq 'paused' } $WaitSeconds `
        'Pause requested, but a follower has not confirmed exit. Do not publish or rebuild yet; inspect status and worker.log.'
}

function Resume-WorldgenManager {
    Invoke-WorldgenCommand { [IO.File]::Delete($pausedPath) }
    Start-WorldgenManager
}

function Stop-WorldgenManager([int]$WaitSeconds) {
    Pause-WorldgenManager $WaitSeconds
    Invoke-WorldgenCommand { [IO.File]::WriteAllText($shutdownPath, 'Stop the manager after pausing.') }
    Wait-WorldgenCondition { Test-WorldgenLeaseFree $supervisorLeasePath } $WaitSeconds 'The manager has not exited; it may still be finishing a build.'
}
