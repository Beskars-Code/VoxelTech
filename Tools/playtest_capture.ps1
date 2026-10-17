# Runs one playtest capture once no other Unreal process is using the GPU, then
# prints its frame timing, which RHI it ran on (PCD3D_SM5 means D3D12 could not
# start and the game fell back to D3D11, so the numbers are not comparable) and
# any material that failed to compile. Several threads share this machine: run
# captures through this script so they never overlap.
#
#   powershell -File Tools\playtest_capture.ps1 -Name close -Commands "voxel.Terrain.DetailDistance 50" `
#       -Options "-VoxelPlaytestCamera=60,256,50,70,-32"
#   powershell -File Tools\playtest_capture.ps1 -Name wide -Chat "/gamemode creative" `
#       -Options "-VoxelPlaytestFly -VoxelPlaytestLook=-25 -VoxelPlaytestView=behind"
#
# The screenshot goes to Saved\Screenshots\Captures\<Name>\<Name>.png and the log to Saved\Logs\Capture_<Name>.log.
# For the GPU passes: python Tools\diagnostics\read_gpu_profile.py Saved\Logs\Capture_<Name>.log 0.25
#
# Several looks in one run, paying the game's start once (about 4 s per shot instead of about a minute
# per capture): -Shots "name time camera [chat|chat];..." saves Saved\Screenshots\Captures\<Name>\<Name>_<shot>.png each,
# with no frame timing. time is hh:mm or clock (the world's clock); camera is X,Height,Z,Yaw,Pitch or -
# (the player's view); chat lines are sent when the shot starts. -Settle is the wait before the first shot: 8 is
# enough near the camera, keep 15 or more when the far terrain (horizon) matters, as it is still refining before.
#   powershell -File Tools\playtest_capture.ps1 -Name sky -Settle 8 -Shots ("noon 12:00 64,256,64,90,10;" +
#       "sunset 19:58 64,256,64,180,5;newmoon clock 64,256,64,90,8 /time moon new")
#
# The game renders off screen (-RenderOffScreen, with -ForceRes so it stays 1920x1080): no window
# opens, so a capture never takes the keyboard, mouse or focus from whatever the owner is doing.
# -Window shows the game in a window instead, only when the owner asks to watch. While the owner
# plays something else, the GPU is shared: add -Commands "t.MaxFPS 30" to leave them room, and do
# not compare the frame times with other runs. -Preset light (Tools\presets\light.txt) does that and more: 30 fps, lower
# quality, no far terrain or particles; -Preset performance shows the frame rate on screen (and in the screenshot).
param(
    [Parameter(Mandatory = $true)][string]$Name,
    [string]$Commands = "",
    [string]$Preset = "default",
    [string]$Chat = "",
    [string]$Options = "",
    [string]$Shots = "",
    [int]$Settle = 15,
    [int]$WaitMinutes = 30,
    [int]$TimeoutSeconds = 300,
    [switch]$Window,
    [switch]$AbortOnOtherUnreal,
    [ValidateRange(0, 1024)][double]$MinCommitHeadroomGiB = 0
)

function Wait-CaptureTurn($Mutex, [TimeSpan]$Timeout) {
    try { return $Mutex.WaitOne($Timeout) }
    catch [System.Threading.AbandonedMutexException] { return $true }
}

function Get-CaptureGuardReason([int]$OwnGamePid = 0) {
    if ($AbortOnOtherUnreal) {
        $other = @(Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $OwnGamePid })
        if ($other.Count) { return "Another Unreal process is running: $($other.Id -join ',')." }
    }
    if ($MinCommitHeadroomGiB -gt 0) {
        $memory = Get-CimInstance Win32_PerfFormattedData_PerfOS_Memory -ErrorAction Stop
        if ($memory.CommitLimit -le 0) { throw 'System commit counter is unavailable.' }
        $headroom = ([double]$memory.CommitLimit - [double]$memory.CommittedBytes) / 1GB
        if ($headroom -lt $MinCommitHeadroomGiB) { return "Commit headroom $headroom GiB is below $MinCommitHeadroomGiB GiB." }
    }
    return ''
}

function Assert-CaptureGameOwnership($Game, [DateTime]$CreatedUtc) {
    $current = Get-CimInstance Win32_Process -Filter "ProcessId = $($Game.Id)" -ErrorAction Stop
    $projectArgument = '(?:^|\s)"?' + [regex]::Escape((Join-Path $project 'VoxelTech.uproject')) + '"?(?=\s|$)'
    $shotArgument = '(?:^|\s)-VoxelPlaytest=(?:"' + [regex]::Escape($shot) + '"|' + [regex]::Escape($shot) + ')(?=\s|$)'
    $checks = @(
        $current.ProcessId -eq $Game.Id
        $current.ParentProcessId -eq $PID
        $current.ExecutablePath -eq $editor
        $current.CreationDate.ToUniversalTime().ToString('yyyyMMddHHmmssffffff') -eq $CreatedUtc.ToString('yyyyMMddHHmmssffffff')
        $current.CommandLine -match $projectArgument
        $current.CommandLine -match $shotArgument
    )
    if ($checks -contains $false) { throw 'Game PID, creation time, executable, parent, project or capture flag did not match; refusing termination.' }
}

function Write-CaptureGuardReport([string]$Stage, [string]$Reason, [int]$GamePid = 0) {
    try {
        $reportDirectory = Join-Path $project "Saved/Diagnostics/Captures/$Name"
        [void][IO.Directory]::CreateDirectory($reportDirectory)
        [ordered]@{ Utc = [DateTime]::UtcNow.ToString('o'); Name = $Name; Stage = $Stage; Reason = $Reason; GamePid = $GamePid;
            GameCreatedUtc = $(if ($GamePid) { $gameCreatedUtc.ToString('o') } else { $null }); Project = $project; Screenshot = $shot;
            AbortOnOtherUnreal = [bool]$AbortOnOtherUnreal; MinCommitHeadroomGiB = $MinCommitHeadroomGiB } |
            ConvertTo-Json | Set-Content -LiteralPath (Join-Path $reportDirectory 'guard.json') -Encoding UTF8 -ErrorAction Stop
    } catch { Write-Warning "Capture guard could not save its report: $($_.Exception.Message)" -WarningAction Continue }
}

function Wait-GuardedGameExit($Game, [DateTime]$CreatedUtc) {
    $cleanupNeeded = $false
    while ($true) {
        try {
            if ($Game.HasExited) {
                if ($cleanupNeeded) { Write-CaptureGuardReport 'cleanup_aborted' 'Interrupted wrapper cleanup confirmed owned game exit.' $Game.Id }
                return
            }
            $cleanupNeeded = $true
            Write-CaptureGuardReport 'cleanup_stop_requested' 'Wrapper cleanup requires confirmed owned game exit.' $Game.Id
            Assert-CaptureGameOwnership $Game $CreatedUtc
            $Game.Kill()
            [void]$Game.WaitForExit(1000)
        } catch {
            Write-CaptureGuardReport 'cleanup_waiting' $_.Exception.Message $Game.Id
            Start-Sleep -Seconds 1
        }
    }
}

$guarded = $AbortOnOtherUnreal -or $MinCommitHeadroomGiB -gt 0
# A shot's /tp waits up to 180 s for its move (the database holds every move while it writes a snapshot), then is
# skipped: leave room for that before stopping the game, unless a limit was given.
if ($Shots -match '/tp ' -and -not $PSBoundParameters.ContainsKey('TimeoutSeconds')) { $TimeoutSeconds += 180 }
$game = $null
$gameCreatedUtc = [DateTime]::MinValue
$deadline = (Get-Date).AddMinutes($WaitMinutes)
$captureMutex = [System.Threading.Mutex]::new($false, 'Local\VoxelTech.PlaytestCapture')
$ownsCaptureMutex = $false
try {
    $ownsCaptureMutex = Wait-CaptureTurn $captureMutex ([TimeSpan]::FromMinutes($WaitMinutes))
    if (-not $ownsCaptureMutex) { Write-Output "Another capture still owns the GPU after $WaitMinutes minutes"; exit 1 }
    $project = Split-Path -Parent $PSScriptRoot
    $editor = "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"

    # Other captures wait on the mutex above; this only waits out an editor, a commandlet or a game started another
    # way, until no Unreal process has run for 1 second (4 checks).
    $quiet = 0
    while ($quiet -lt 4) {
        if ((Get-Date) -gt $deadline) { Write-Output "GPU still busy after $WaitMinutes minutes"; exit 1 }
        if (Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue) { $quiet = 0 } else { $quiet += 1 }
        Start-Sleep -Milliseconds 250
    }

    $shotDirectory = Join-Path $project "Saved\Screenshots\Captures\$Name"
    [void][IO.Directory]::CreateDirectory($shotDirectory)
    $shot = Join-Path $shotDirectory "$Name.png"
    $log = "Capture_$Name.log"
    $logPath = Join-Path $project "Saved\Logs\$log"
    $shotNames = @($Shots -split ";" | ForEach-Object { ($_.Trim() -split "\s+")[0] } | Where-Object { $_ })
    $shotPaths = @($shotNames | ForEach-Object { Join-Path $shotDirectory "${Name}_$_.png" })
    Remove-Item -LiteralPath (@($shot, $logPath) + $shotPaths) -ErrorAction SilentlyContinue
    # The preset's commands run after the uncapped frame rate and before -Commands, so either can override it.
    $presetCommands = & (Join-Path $PSScriptRoot 'presets/read_preset.ps1') -Name $Preset
    $exec = (@("r.VSync 0, t.MaxFPS 0", $presetCommands, $Commands) | Where-Object { $_ }) -join ', '
    $captureBinary = (Get-FileHash -LiteralPath (Join-Path $project 'Binaries/Win64/UnrealEditor-VoxelTech.dll') -Algorithm SHA256).Hash
    $screen = if ($Window) { "-windowed" } else { "-RenderOffScreen -ForceRes -windowed" }
    $arguments = "`"$project\VoxelTech.uproject`" -game $screen -ResX=1920 -ResY=1080 -nosound -ExecCmds=`"$exec`" " +
        "-VoxelPlaytest=`"$shot`" -VoxelPlaytestSettle=$Settle $Options -log=$log -VoxelCaptureBinary=$captureBinary" +
        $(if ($Chat) { " -VoxelPlaytestChat=`"$Chat`"" } else { "" }) +
        $(if ($Shots) { " -VoxelPlaytestShots=`"$Shots`"" } else { "" })
    try { $admissionReason = Get-CaptureGuardReason }
    catch { $admissionReason = "Capture guard read failed: $($_.Exception.Message)" }
    if ($admissionReason) {
        Write-CaptureGuardReport 'admission_aborted' $admissionReason
        Write-Output "ABORTED before launch: $admissionReason"
        exit 1
    }
    $launched = Get-Date
    $game = Start-Process -FilePath $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
    if ($guarded) { [void]$game.Handle }
    $gameCreatedUtc = $game.StartTime.ToUniversalTime()
    $others = 0
    $closing = $null
    $guardAbortReason = ''
    $guardTerminationReason = ''
    $stopRequested = $false
    while (-not $game.HasExited) {
        if ($stopRequested) { [void]$game.WaitForExit(1000); continue }
        if ($guarded -and -not $guardAbortReason) {
            try { $guardAbortReason = Get-CaptureGuardReason $game.Id }
            catch { $guardAbortReason = "Capture guard read failed: $($_.Exception.Message)" }
        }
        if (Get-Process UnrealEditor -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $game.Id }) { $others++ }
        # Some shutdowns hang after the capture is written: give the game 15 s once it starts exiting.
        if (-not $closing -and (Test-Path $logPath) -and (Select-String -Path $logPath -Pattern "Exiting ShaderCompilingThread" -Quiet)) { $closing = Get-Date }
        $hung = $closing -and ((Get-Date) - $closing).TotalSeconds -gt 15
        if ($hung -or ((Get-Date) - $game.StartTime).TotalSeconds -gt $TimeoutSeconds -or $guardAbortReason) {
            if ($guarded) {
                $guardTerminationReason = if ($guardAbortReason) { $guardAbortReason }
                    elseif ($hung) { 'Game shutdown remained active for more than 15 seconds.' }
                    else { "Game exceeded the $TimeoutSeconds second timeout." }
                try { Assert-CaptureGameOwnership $game $gameCreatedUtc }
                catch {
                    Write-CaptureGuardReport 'termination_refused' $_.Exception.Message $game.Id
                    Write-Output "Capture guard could not verify its game: $($_.Exception.Message)"
                    Start-Sleep -Seconds 1
                    continue
                }
            }
            if ($guarded) {
                Write-CaptureGuardReport 'game_stop_requested' $guardTerminationReason $game.Id
                try { $game.Kill(); $stopRequested = $true }
                catch {
                    Write-CaptureGuardReport 'termination_failed' $_.Exception.Message $game.Id
                    Start-Sleep -Seconds 1
                    continue
                }
                Write-Output "STOP requested for game $($game.Id): $guardTerminationReason"
                continue
            }
            $game.Kill()
            if (-not $hung) { Write-Output "KILLED after $TimeoutSeconds s" }
            break
        }
        # Returns as soon as the game exits; between checks the log scan stays off the CPU the game is timing.
        [void]$game.WaitForExit(1000)
    }

    Write-Output "== $Name (another Unreal process ran alongside in $others checks)"
    Select-String -Path $logPath -Pattern "FPS average|Average GPU|Average RenderThread|Average GameThread|E_OUTOFMEMORY|Failed to compile Material|shaderplatform=|Fixed camera" |
        ForEach-Object { $line = $_.Line; $at = [Math]::Max(0, $line.IndexOf("Log")); $line.Substring($at, [Math]::Min(220, $line.Length - $at)) } |
        Select-Object -Unique
    if ($Shots) {
        # Only files this run wrote count: an old one may have been locked and survived the delete above.
        foreach ($path in $shotPaths) {
            $saved = (Test-Path -LiteralPath $path) -and ((Get-Item -LiteralPath $path).LastWriteTime -ge $launched)
            if ($saved) { Write-Output "shot: $path" } else { Write-Output "missing shot: $path" }
        }
        Select-String -Path $logPath -Pattern "VoxelPlaytestShots:|Shot .*: no player" | ForEach-Object { $_.Line }
    } elseif (Test-Path $shot) { Write-Output "screenshot: $shot" } else { Write-Output "no screenshot" }
    Write-Output ("game ran {0:N0} s" -f ((Get-Date) - $launched).TotalSeconds)
    if ($guardTerminationReason) {
        Write-CaptureGuardReport 'game_aborted' $guardTerminationReason $game.Id
        exit 1
    }
    if ($guarded) { Write-CaptureGuardReport 'completed' 'Owned game and wrapper cleanup completed without a guard abort.' $game.Id }
} finally {
    if ($guarded -and $game) { Wait-GuardedGameExit $game $gameCreatedUtc }
    if ($ownsCaptureMutex) { $captureMutex.ReleaseMutex() }
    $captureMutex.Dispose()
}
