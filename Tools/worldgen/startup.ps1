# Windows sign-in is an adapter over the same supervisor used by manual starts.
$startupArguments = '-NoProfile -NonInteractive -WindowStyle Hidden -File "{0}" supervise' -f $managerEntry

function Get-WorldgenTaskName {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { $bytes = $sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($projectRoot.ToUpperInvariant())) }
    finally { $sha.Dispose() }
    $suffix = ([BitConverter]::ToString($bytes)).Replace('-', '').Substring(0, 12)
    return "VoxelTech Worldgen $suffix"
}

function Get-WorldgenTask {
    return Get-ScheduledTask -TaskName (Get-WorldgenTaskName) -ErrorAction SilentlyContinue
}

function Assert-WorldgenTaskOwner($Task) {
    if ($null -eq $Task) { return }
    if (-not (Test-WorldgenTaskAction $Task)) { throw 'The existing startup task belongs to another command; it was not changed.' }
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    if ((Get-WorldgenAccountSid $Task.Principal.UserId) -eq $identity.User.Value) { return }
    throw 'The existing startup task belongs to another Windows account; it was not changed.'
}

function Get-WorldgenAccountSid([string]$Account) {
    if ($Account -like 'S-1-*') { return ([Security.Principal.SecurityIdentifier]::new($Account)).Value }
    return ([Security.Principal.NTAccount]::new($Account)).Translate([Security.Principal.SecurityIdentifier]).Value
}

function Test-WorldgenTaskAction($Task) {
    return $Task.Actions.Count -eq 1 -and $Task.Actions.Execute -ieq $powershellExe -and $Task.Actions.Arguments -ceq $startupArguments
}

function Start-WorldgenHost {
    $task = Get-WorldgenTask
    Assert-WorldgenTaskOwner $task
    if ($null -ne $task) { Start-ScheduledTask -TaskName (Get-WorldgenTaskName); return }
    Start-Process -FilePath $powershellExe -ArgumentList $startupArguments -WorkingDirectory $projectRoot -WindowStyle Hidden `
        -RedirectStandardOutput (Join-Path $runtimeRoot 'manager.log') -RedirectStandardError (Join-Path $runtimeRoot 'manager-error.log') | Out-Null
}

function Install-WorldgenStartup([int]$WaitSeconds) {
    $existing = Get-WorldgenTask
    Assert-WorldgenTaskOwner $existing
    $user = [Security.Principal.WindowsIdentity]::GetCurrent().Name
    $action = New-ScheduledTaskAction -Execute $powershellExe -Argument $startupArguments -WorkingDirectory $projectRoot
    $trigger = New-ScheduledTaskTrigger -AtLogOn -User $user
    $principal = New-ScheduledTaskPrincipal -UserId $user -LogonType Interactive -RunLevel Limited
    $settings = New-ScheduledTaskSettingsSet -MultipleInstances IgnoreNew -ExecutionTimeLimit ([TimeSpan]::Zero) `
        -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) -StartWhenAvailable `
        -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -DisallowHardTerminate
    Register-ScheduledTask -TaskName (Get-WorldgenTaskName) -Action $action -Trigger $trigger -Principal $principal -Settings $settings `
        -Description "Keeps this project's worldgen follower running. Use Tools/worldgen/manage.ps1 pause before publishing or rebuilding." -Force | Out-Null
    $wasPaused = [IO.File]::Exists($pausedPath)
    Stop-WorldgenManager $WaitSeconds
    if (-not $wasPaused) { Invoke-WorldgenCommand { [IO.File]::Delete($pausedPath) } }
    Start-WorldgenManager
}

function Uninstall-WorldgenStartup([int]$WaitSeconds) {
    $task = Get-WorldgenTask
    Assert-WorldgenTaskOwner $task
    if ($null -ne $task) { Disable-ScheduledTask -TaskName (Get-WorldgenTaskName) | Out-Null }
    Stop-WorldgenManager $WaitSeconds
    if ($null -ne $task) { Unregister-ScheduledTask -TaskName (Get-WorldgenTaskName) -Confirm:$false }
}
