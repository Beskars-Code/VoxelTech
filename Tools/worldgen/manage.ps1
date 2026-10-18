# Hidden, restartable world generation for this project. Pause before any other world writer.
#   powershell -NoProfile -File Tools/worldgen/manage.ps1 install
#   powershell -NoProfile -File Tools/worldgen/manage.ps1 status -Json
#   powershell -NoProfile -File Tools/worldgen/manage.ps1 pause
#   powershell -NoProfile -File Tools/worldgen/manage.ps1 resume
param(
    [Parameter(Position = 0)]
    [ValidateSet('install', 'start', 'status', 'pause', 'resume', 'uninstall', 'supervise')]
    [string]$Action = 'status',
    [ValidateRange(1, 600)][int]$WaitSeconds = 120,
    [switch]$Json
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'runtime.ps1')
. (Join-Path $PSScriptRoot 'supervisor.ps1')
. (Join-Path $PSScriptRoot 'startup.ps1')

$commands = @{
    install = { Install-WorldgenStartup $WaitSeconds }
    start = { Start-WorldgenManager }
    status = { }
    pause = { Pause-WorldgenManager $WaitSeconds }
    resume = { Resume-WorldgenManager }
    uninstall = { Uninstall-WorldgenStartup $WaitSeconds }
    supervise = { Invoke-WorldgenSupervisor }
}
& $commands[$Action]
if ($Action -eq 'supervise') { return }
$status = Get-WorldgenStatus
$task = Get-WorldgenTask
$status | Add-Member -NotePropertyName StartupInstalled -NotePropertyValue ($null -ne $task)
if ($Json) { $status | ConvertTo-Json; return }
Write-Output "worldgen --follow: $($status.Mode)"
if ($status.LastError) { Write-Output $status.LastError }
Write-Output "Worker PID: $($status.WorkerPids -join ', '); Windows startup: $($status.StartupInstalled)"
Write-Output "Log: $($status.Log)"
