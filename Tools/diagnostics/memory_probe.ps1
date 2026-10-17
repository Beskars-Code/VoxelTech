# Runs the game headless (-nullrhi: no window, no GPU) and samples its private memory and the
# machine's free commit memory every -Interval seconds, then prints when it connected, subscribed and
# the player arrived. Stops the game early if free commit memory falls below -MinHeadroomGiB, so it
# never starves other programs. Needs the database server running.
#
#   powershell -File Tools\diagnostics\memory_probe.ps1 -Name baseline
#   powershell -File Tools\diagnostics\memory_probe.ps1 -Name no_horizon -Commands "voxel.Horizon 0" -Seconds 90
#
# The log goes to Saved\Logs\Mem_<Name>.log.
param(
    [Parameter(Mandatory = $true)][string]$Name,
    [string]$Commands = "",
    [int]$Seconds = 150,
    [int]$Interval = 10,
    [double]$MinHeadroomGiB = 6
)

$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
# Every game on this machine logs in as the same player, so take the capture lock and wait until no
# other Unreal process runs, as Tools\playtest_capture.ps1 does.
$captureMutex = [System.Threading.Mutex]::new($false, 'Local\VoxelTech.PlaytestCapture')
try { [void]$captureMutex.WaitOne([TimeSpan]::FromMinutes(30)) } catch [System.Threading.AbandonedMutexException] { }
while (Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue) { Start-Sleep -Seconds 3 }
$log = "Mem_$Name.log"
$logPath = Join-Path $project "Saved\Logs\$log"
Remove-Item $logPath -ErrorAction SilentlyContinue
$exec = if ($Commands) { " -ExecCmds=`"$Commands`"" } else { "" }
$arguments = "`"$project\VoxelTech.uproject`" -game -nullrhi -unattended -nosplash -nosound -log=$log$exec"
$game = Start-Process -FilePath "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
    -ArgumentList $arguments -WindowStyle Hidden -PassThru
$peak = 0.0
for ($elapsed = $Interval; $elapsed -le $Seconds; $elapsed += $Interval) {
    Start-Sleep -Seconds $Interval
    $process = Get-Process -Id $game.Id -ErrorAction SilentlyContinue
    if (-not $process) { Write-Output "game exited after $elapsed s"; break }
    $private = $process.PrivateMemorySize64 / 1GB
    $peak = [Math]::Max($peak, $private)
    $headroom = (Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory / 1MB
    Write-Output ("{0,4} s  private {1,5:N1} GiB  free commit {2,5:N1} GiB" -f $elapsed, $private, $headroom)
    if ($headroom -lt $MinHeadroomGiB) { Write-Output "free commit below $MinHeadroomGiB GiB: stopping"; break }
}
if (-not $game.HasExited) { Stop-Process -Id $game.Id -Force }
$captureMutex.ReleaseMutex()
$captureMutex.Dispose()
Write-Output ("== {0}: peak private {1:N1} GiB" -f $Name, $peak)
Select-String -Path $logPath -Pattern 'Connected as|Subscribed:|Section cells:|Arrived at|Horizon coverage ready' |
    Select-Object -First 8 |
    ForEach-Object { $line = $_.Line; $at = [Math]::Max(0, $line.IndexOf('Log')); $line.Substring(1, 23) + ' ' + $line.Substring($at, [Math]::Min(150, $line.Length - $at)) }
