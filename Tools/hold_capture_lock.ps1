# Holds the playtest capture lock (the mutex Tools\playtest_capture.ps1 and Tools\diagnostics\memory_probe.ps1 take) while
# the live world changes (publish, sync_content, worldgen --rebuild, a game build), so no capture starts mid-change.
# Start it hidden; it waits for a running capture to finish, writes Saved\Diagnostics\capture_lock.held once it owns
# the lock, and lets go when Saved\Diagnostics\capture_lock.release appears (or after -MaxMinutes).
#   Start-Process powershell -WindowStyle Hidden -ArgumentList '-File','Tools\hold_capture_lock.ps1'
param([string]$Held = "$PSScriptRoot/../Saved/Diagnostics/capture_lock.held", [string]$Release = "$PSScriptRoot/../Saved/Diagnostics/capture_lock.release", [int]$MaxMinutes = 90)
$held = $Held; $release = $Release
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $held) | Out-Null
Remove-Item $release -ErrorAction SilentlyContinue
$m = [System.Threading.Mutex]::new($false, 'Local\VoxelTech.PlaytestCapture')
try { $owns = $m.WaitOne([TimeSpan]::FromMinutes(60)) } catch [System.Threading.AbandonedMutexException] { $owns = $true }
if (-not $owns) { Set-Content $held 'timeout'; exit 1 }
Set-Content $held ("held " + (Get-Date -Format o))
$deadline = (Get-Date).AddMinutes($MaxMinutes)
while (-not (Test-Path $release) -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 2 }
$m.ReleaseMutex(); $m.Dispose(); Remove-Item $held -ErrorAction SilentlyContinue
