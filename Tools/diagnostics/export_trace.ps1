# Exports a completed Unreal trace through UE's built-in headless Insights commands.
# Example: powershell -File Tools/diagnostics/export_trace.ps1 Saved/Profiling/horizon_cold_arrival.utrace
param(
    [Parameter(Mandatory = $true, Position = 0)][string]$TraceFile,
    [ValidateRange(0, 1000000000)][double]$StartSeconds = 0,
    [double]$EndSeconds = -1,
    [ValidatePattern('^[A-Za-z0-9_*,?]+$')][string]$Threads = 'GameThread,Render*,RHI*'
)

$ErrorActionPreference = 'Stop'
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$trace = (Resolve-Path -LiteralPath $TraceFile).ProviderPath
$insights = 'Z:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealInsights.exe'
$null = Get-Item -LiteralPath $insights
# A writer still holding the trace open must finish before offline analysis.
$closedTrace = [IO.File]::Open($trace, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
$closedTrace.Dispose()
if ($EndSeconds -ge 0 -and $EndSeconds -lt $StartSeconds) { throw 'EndSeconds must be at least StartSeconds, or negative for the whole remaining trace.' }

$stamp = Get-Date -Format 'yyyyMMdd_HHmmss_fff'
$name = [IO.Path]::GetFileNameWithoutExtension($trace)
$output = Join-Path $project "Saved\Diagnostics\TraceExports\${name}_$stamp"
$null = New-Item -ItemType Directory -Path $output
$response = Join-Path $output 'export.rsp'
$log = Join-Path $output 'insights.log'
$culture = [Globalization.CultureInfo]::InvariantCulture
$interval = ' -startTime=' + $StartSeconds.ToString('R', $culture)
if ($EndSeconds -ge 0) { $interval += ' -endTime=' + $EndSeconds.ToString('R', $culture) }
$csvRoot = $output.Replace('\', '/')
$csvPaths = @("$csvRoot/threads.csv", "$csvRoot/timers.csv", "$csvRoot/events.csv", "$csvRoot/statistics.csv")
$commands = @(
    "TimingInsights.ExportThreads `"$($csvPaths[0])`""
    "TimingInsights.ExportTimers `"$($csvPaths[1])`""
    "TimingInsights.ExportTimingEvents `"$($csvPaths[2])`" -columns=ThreadId,ThreadName,TimerId,TimerName,StartTime,EndTime,Duration,Depth -threads=$Threads$interval"
    "TimingInsights.ExportTimerStatistics `"$($csvPaths[3])`" -threads=$Threads$interval -sortBy=TotalInclusiveTime -sortOrder=Descending"
)
[IO.File]::WriteAllLines($response, $commands, [Text.UTF8Encoding]::new($false))
$arguments = @(
    "-OpenTraceFile=`"$trace`""
    '-Unattended -NoUI -NullRHI -AutoQuit'
    "-ABSLOG=`"$log`""
    "-ExecOnAnalysisCompleteCmd=`"@=$($response.Replace('\', '/'))`""
) -join ' '
Write-Output "Headless Insights export: $output"
$process = Start-Process -FilePath $insights -ArgumentList $arguments -WorkingDirectory $project -WindowStyle Hidden -Wait -PassThru
if ($process.ExitCode -ne 0) { throw "Insights exited $($process.ExitCode); inspect $log" }

function Read-CsvEvidence([string]$Path) {
    $entry = Get-Item -LiteralPath $Path
    if ($entry.Length -eq 0) { throw "Insights produced an empty CSV: $Path" }
    $first = Import-Csv -LiteralPath $Path | Select-Object -First 1
    if ($null -eq $first) { throw "Insights produced no data rows: $Path" }
    [PSCustomObject]@{
        Path = [string]$Path
        Bytes = [int64]$entry.Length
        SHA256 = [string](Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
        Columns = @($first.PSObject.Properties.Name | ForEach-Object { [string]$_ })
    }
}

$exports = @($csvPaths | ForEach-Object { Read-CsvEvidence $_ })
$result = [PSCustomObject]@{
    Trace = [string]$trace
    TraceSHA256 = [string](Get-FileHash -LiteralPath $trace -Algorithm SHA256).Hash
    Insights = [string]$insights
    Arguments = [string]$arguments
    ExitCode = [int]$process.ExitCode
    CompletedUtc = [string][DateTime]::UtcNow.ToString('o')
    Exports = $exports
}
$manifest = Join-Path $output 'export.json'
[IO.File]::WriteAllText($manifest, ($result | ConvertTo-Json -Depth 4), [Text.UTF8Encoding]::new($false))
Write-Output "Verified CSV data rows; manifest: $manifest"
