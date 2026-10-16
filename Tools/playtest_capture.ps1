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
# The screenshot goes to Saved\Screenshots\<Name>.png and the log to Saved\Logs\Capture_<Name>.log.
# For the GPU passes: python Tools\read_gpu_profile.py Saved\Logs\Capture_<Name>.log 0.25
#
# Several looks in one run, paying the game's start once (about 4 s per shot instead of about a minute
# per capture): -Shots "name time camera [chat|chat];..." saves Saved\Screenshots\<Name>_<shot>.png each,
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
# not compare the frame times with other runs.
param(
    [Parameter(Mandatory = $true)][string]$Name,
    [string]$Commands = "",
    [string]$Chat = "",
    [string]$Options = "",
    [string]$Shots = "",
    [int]$Settle = 15,
    [int]$WaitMinutes = 30,
    [int]$TimeoutSeconds = 300,
    [switch]$Window
)

function Wait-CaptureTurn($Mutex, [TimeSpan]$Timeout) {
    try { return $Mutex.WaitOne($Timeout) }
    catch [System.Threading.AbandonedMutexException] { return $true }
}

$deadline = (Get-Date).AddMinutes($WaitMinutes)
$captureMutex = [System.Threading.Mutex]::new($false, 'Local\VoxelTech.PlaytestCapture')
$ownsCaptureMutex = $false
try {
    $ownsCaptureMutex = Wait-CaptureTurn $captureMutex ([TimeSpan]::FromMinutes($WaitMinutes))
    if (-not $ownsCaptureMutex) { Write-Output "Another capture still owns the GPU after $WaitMinutes minutes"; exit 1 }
    $project = Split-Path -Parent $PSScriptRoot
    $editor = "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"

    # Other captures wait on the mutex above; this only waits out an editor, a commandlet or a game started another
    # way, until no Unreal process has run for 3 seconds.
    $quiet = 0
    while ($quiet -lt 3) {
        if ((Get-Date) -gt $deadline) { Write-Output "GPU still busy after $WaitMinutes minutes"; exit 1 }
        if (Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue) { $quiet = 0 } else { $quiet += 1 }
        Start-Sleep -Seconds 1
    }

    $shot = Join-Path $project "Saved\Screenshots\$Name.png"
    $log = "Capture_$Name.log"
    $logPath = Join-Path $project "Saved\Logs\$log"
    $shotNames = @($Shots -split ";" | ForEach-Object { ($_.Trim() -split "\s+")[0] } | Where-Object { $_ })
    $shotPaths = @($shotNames | ForEach-Object { Join-Path $project "Saved\Screenshots\${Name}_$_.png" })
    Remove-Item -LiteralPath (@($shot, $logPath) + $shotPaths) -ErrorAction SilentlyContinue
    $exec = "r.VSync 0, t.MaxFPS 0" + $(if ($Commands) { ", $Commands" } else { "" })
    $captureBinary = (Get-FileHash -LiteralPath (Join-Path $project 'Binaries/Win64/UnrealEditor-VoxelTech.dll') -Algorithm SHA256).Hash
    $screen = if ($Window) { "-windowed" } else { "-RenderOffScreen -ForceRes -windowed" }
    $arguments = "`"$project\VoxelTech.uproject`" -game $screen -ResX=1920 -ResY=1080 -nosound -ExecCmds=`"$exec`" " +
        "-VoxelPlaytest=`"$shot`" -VoxelPlaytestSettle=$Settle $Options -log=$log -VoxelCaptureBinary=$captureBinary" +
        $(if ($Chat) { " -VoxelPlaytestChat=`"$Chat`"" } else { "" }) +
        $(if ($Shots) { " -VoxelPlaytestShots=`"$Shots`"" } else { "" })
    $launched = Get-Date
    $game = Start-Process -FilePath $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
    $others = 0
    $closing = $null
    while (-not $game.HasExited) {
        if (Get-Process UnrealEditor -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $game.Id }) { $others++ }
        # Some shutdowns hang after the capture is written: give the game 15 s once it starts exiting.
        if (-not $closing -and (Test-Path $logPath) -and (Select-String -Path $logPath -Pattern "Exiting ShaderCompilingThread" -Quiet)) { $closing = Get-Date }
        $hung = $closing -and ((Get-Date) - $closing).TotalSeconds -gt 15
        if ($hung -or ((Get-Date) - $game.StartTime).TotalSeconds -gt $TimeoutSeconds) {
            $game.Kill()
            if (-not $hung) { Write-Output "KILLED after $TimeoutSeconds s" }
            break
        }
        Start-Sleep -Seconds 1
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
} finally {
    if ($ownsCaptureMutex) { $captureMutex.ReleaseMutex() }
    $captureMutex.Dispose()
}
