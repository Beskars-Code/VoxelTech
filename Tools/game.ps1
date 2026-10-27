# Lets an agent act in a running game: start one off screen, then queue actions in it and read their results.
# The game listens on http://127.0.0.1:8590 (this computer only) when launched with -VoxelDevControl; actions run one
# at a time, in order, across every job (Source/VoxelTech/*/Dev/Control/).
#
#   powershell -File Tools\game.ps1 start [-Preset light|performance] [-Window] [-IdleMinutes 15] [-Resolution 3840x2160]
#   powershell -File Tools\game.ps1 run "tp -192 260 -192" "wait 3" "screenshot spawn" "state"
#   powershell -File Tools\game.ps1 run -File Saved\my_actions.txt      (one action per line, # comments)
#   powershell -File Tools\game.ps1 run "move forward 2" -NoWait        (queues and returns the job id at once)
#   powershell -File Tools\game.ps1 job 12 | status | actions | cancel | stop
#
# run waits for its job and prints each line's outcome; it exits 1 when one failed (the rest of that job is skipped).
# start waits for the capture lock like a capture (it holds it while the game runs, so captures wait), then until no
# other Unreal process runs, launches the game where the player left, closes the start menu and returns once the player
# has arrived. The game quits by itself after -IdleMinutes with no request. stop and cancel act only on that session's
# game. The owner's game (Tools\play.ps1) takes run too: act in it only when the owner asks, as it moves their player.
param(
    [Parameter(Position = 0, Mandatory = $true)][ValidateSet('start', 'run', 'job', 'status', 'actions', 'cancel', 'stop', 'hold')]
    [string]$Command,
    [Parameter(Position = 1, ValueFromRemainingArguments = $true)][string[]]$Lines = @(),
    [string]$File = "",
    [switch]$NoWait,
    [int]$TimeoutSeconds = 600,
    [string]$Preset = "default",
    [switch]$Window,
    # The game's size in pixels, width x height (screenshots are this size too).
    [ValidatePattern('^\d{3,5}x\d{3,5}$')][string]$Resolution = "1920x1080",
    [int]$IdleMinutes = 15,
    [int]$WaitMinutes = 30,
    [int]$Port = 8590
)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$editor = "Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
$base = "http://127.0.0.1:$Port"
$session = Join-Path $project 'Saved\DevControl\session.json'

function Invoke-Game([string]$Method, [string]$Path, [string]$Body = $null) {
    # The game refuses requests without this header, so a web page open on this computer cannot drive it.
    $request = @{ Method = $Method; Uri = "$base$Path"; TimeoutSec = 10; UseBasicParsing = $true; Headers = @{ 'X-VoxelDev' = '1' } }
    if ($Body) { $request.Body = [Text.Encoding]::UTF8.GetBytes($Body); $request.ContentType = 'text/plain; charset=utf-8' }
    try { return Invoke-RestMethod @request }
    catch [System.Net.WebException] {
        if ($_.ErrorDetails.Message) { throw ($_.ErrorDetails.Message | ConvertFrom-Json).error }
        throw "No game answers on $base (start one with: game.ps1 start)"
    }
}

# The game's status, or nothing while no game answers (not started, still loading, closing).
function Get-Status {
    try { return Invoke-Game GET /status } catch { return $null }
}

# The session game.ps1 start left (Saved\DevControl\session.json), if its game is the one answering: stop and cancel
# act only on it, never on the owner's game.
function Assert-OwnSession {
    if (-not (Test-Path -LiteralPath $session)) { throw "No agent session (game.ps1 start): the game answering, if any, is the owner's" }
    $own = Get-Content -LiteralPath $session -Raw | ConvertFrom-Json
    $status = Get-Status
    if ($status -and $status.pid -ne $own.Pid) { throw "The game answering (pid $($status.pid)) is not this session's ($($own.Pid))" }
    return $own
}

function Write-Job($Job) {
    foreach ($step in $Job.steps) {
        Write-Output ("{0} {1}" -f $(if ($step.ok) { 'ok    ' } else { 'FAILED' }), $step.line)
        if ($step.text) { $step.text -split "`n" | ForEach-Object { Write-Output "       $_" } }
    }
    $left = $Job.lines - @($Job.steps).Count
    if ($Job.state -ne 'done' -and $left -gt 0) { Write-Output "job $($Job.id) $($Job.state): $left line(s) not run" }
}

function Wait-Job([int]$Id) {
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ($true) {
        $job = Invoke-Game GET "/job?id=$Id"
        if ($job.state -notin 'queued', 'running') { return $job }
        if ((Get-Date) -gt $deadline) { throw "job $Id still $($job.state) after $TimeoutSeconds s (game.ps1 job $Id)" }
        Start-Sleep -Milliseconds 250
    }
}

# The session's own process: holds the capture lock while its game runs, as a capture does, so no capture or other
# session shares the player or the GPU with it. game.ps1 start runs it hidden.
function Start-Session {
    $mutex = [System.Threading.Mutex]::new($false, 'Local\VoxelTech.PlaytestCapture')
    $owns = $false
    try {
        try { $owns = $mutex.WaitOne([TimeSpan]::FromMinutes($WaitMinutes)) } catch [System.Threading.AbandonedMutexException] { $owns = $true }
        if (-not $owns) { return }
        $quiet = 0
        $deadline = (Get-Date).AddMinutes($WaitMinutes)
        while ($quiet -lt 4) {
            if ((Get-Date) -gt $deadline) { return }
            if (Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue) { $quiet = 0 } else { $quiet += 1 }
            Start-Sleep -Milliseconds 250
        }
        $exec = & (Join-Path $PSScriptRoot 'presets\read_preset.ps1') -Name $Preset
        $screen = if ($Window) { "-windowed" } else { "-RenderOffScreen -ForceRes -windowed" }
        $width, $height = $Resolution -split 'x'
        $arguments = "`"$project\VoxelTech.uproject`" -game $screen -ResX=$width -ResY=$height -nosound" +
            $(if ($exec) { " -ExecCmds=`"$exec`"" } else { "" }) +
            " -VoxelDevControl -VoxelDevControlPort=$Port -VoxelDevControlIdleQuit=$($IdleMinutes * 60) -log=DevGame.log"
        $game = Start-Process -FilePath $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $session))
        [ordered]@{ Pid = $game.Id; Port = $Port; Preset = $Preset; Started = (Get-Date).ToString('o'); Log = 'Saved\Logs\DevGame.log' } |
            ConvertTo-Json | Set-Content -LiteralPath $session -Encoding UTF8
        $game.WaitForExit()
    } finally {
        Remove-Item -LiteralPath $session -ErrorAction SilentlyContinue
        if ($owns) { $mutex.ReleaseMutex() }
        $mutex.Dispose()
    }
}

function Start-Game {
    if (Get-Status) { Write-Output "A game already answers on $base (an agent's session, or the owner's game): use it, or game.ps1 stop first"; exit 1 }
    $holder = @('-NoProfile', '-File', "`"$PSCommandPath`"", 'hold', '-Preset', $Preset, '-IdleMinutes', $IdleMinutes, '-WaitMinutes', $WaitMinutes, '-Port', $Port, '-Resolution', $Resolution)
    if ($Window) { $holder += '-Window' }
    $hold = Start-Process powershell -ArgumentList $holder -WindowStyle Hidden -PassThru
    $deadline = (Get-Date).AddMinutes($WaitMinutes + 5)
    $said = ''
    $failure = ''
    while (-not $failure) {
        if ($hold.HasExited) { $failure = "The session ended before the game was ready (capture lock or Unreal busy for $WaitMinutes minutes, or the game quit: Saved\Logs\DevGame.log)"; break }
        if ((Get-Date) -gt $deadline) { $failure = "The game is not ready after $($WaitMinutes + 5) minutes (Saved\Logs\DevGame.log)"; break }
        $status = Get-Status
        $state = if (-not (Test-Path -LiteralPath $session)) { 'Waiting for the capture lock and for other Unreal processes to end...' }
            elseif (-not $status) { 'Game starting...' }
            elseif (-not $status.ready) { 'Game connected, waiting for the player to arrive...' }
            else { '' }
        if (-not $state) { break }
        if ($state -ne $said) { Write-Output $state; $said = $state }
        Start-Sleep -Milliseconds 500
    }
    if ($failure) {
        # A session left waiting would launch a game nobody uses, holding the capture lock.
        Stop-Session $hold
        Write-Output $failure
        exit 1
    }
    # The start menu opens with every game: agents start playing at once.
    [void](Wait-Job (Invoke-Game POST /jobs 'screen close').id)
    Write-Output "Game ready on $base (preset $Preset, quits after $IdleMinutes idle minutes; log Saved\Logs\DevGame.log)"
}

# Ends a session that failed to start: its game, if launched, then the process holding the capture lock.
function Stop-Session($Hold) {
    if (Test-Path -LiteralPath $session) {
        $own = Get-Content -LiteralPath $session -Raw | ConvertFrom-Json
        Stop-Process -Id $own.Pid -ErrorAction SilentlyContinue
    }
    Stop-Process -Id $Hold.Id -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $session -ErrorAction SilentlyContinue
}

function Stop-Game {
    [void](Assert-OwnSession)
    [void](Invoke-Game POST /cancel)
    # The game may close before it answers.
    try { [void](Invoke-Game POST /jobs 'quit') } catch {}
    $deadline = (Get-Date).AddSeconds(30)
    while ((Test-Path -LiteralPath $session) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 250 }
    Write-Output $(if (Test-Path -LiteralPath $session) { "Asked the game to quit; it is still closing" } else { "Game closed" })
}

# A game that does not answer, or refuses a job, is one line of output, not a script error.
try {
    switch ($Command) {
        'hold' { Start-Session }
        'start' { Start-Game }
        'stop' { Stop-Game }
        'status' { Invoke-Game GET /status | ConvertTo-Json -Compress }
        'actions' { Invoke-Game GET /actions }
        'cancel' { [void](Assert-OwnSession); [void](Invoke-Game POST /cancel); Write-Output "Cancelled the running action and every queued job" }
        'job' { Write-Job (Invoke-Game GET "/job?id=$($Lines[0])") }
        'run' {
            $body = if ($File) { Get-Content -LiteralPath $File -Raw -Encoding UTF8 } else { $Lines -join "`n" }
            $job = Invoke-Game POST /jobs $body
            if ($NoWait) { Write-Output "queued job $($job.id)"; exit 0 }
            $job = Wait-Job $job.id
            Write-Job $job
            if ($job.state -ne 'done') { exit 1 }
        }
    }
} catch {
    Write-Output $_.Exception.Message
    exit 1
}
