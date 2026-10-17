# Captures the horizon at rising quality settings on the same camera, with binary and workload evidence.
# Stage 1 is the previous default (6 px cells, error-driven splits, 192 MiB); stage 3 is the current default.
param(
    [string]$Prefix = ('horizon_compare_' + (Get-Date -Format 'yyyyMMdd_HHmmss')),
    [int[]]$Stages = @(0, 1, 2, 3, 4, 5, 6),
    [int]$Settle = 45
)

$ErrorActionPreference = 'Stop'

$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$binary = Join-Path $project 'Binaries/Win64/UnrealEditor-VoxelTech.dll'
$records = [Collections.Generic.List[object]]::new()
$presets = @(
    @{ Name = 'coarse_12px'; PixelError = 12; ErrorLOD = 0; CacheMiB = 192; Morph = 1 },
    @{ Name = 'previous_6px_error'; PixelError = 6; ErrorLOD = 1; CacheMiB = 192; Morph = 1 },
    @{ Name = 'budget_512'; PixelError = 6; ErrorLOD = 1; CacheMiB = 512; Morph = 1 },
    @{ Name = 'crisp_4px'; PixelError = 4; ErrorLOD = 0; CacheMiB = 512; Morph = 1 },
    @{ Name = 'crisp_4px_nomorph'; PixelError = 4; ErrorLOD = 0; CacheMiB = 512; Morph = 0 },
    @{ Name = 'fine_3px'; PixelError = 3; ErrorLOD = 0; CacheMiB = 768; Morph = 1 },
    @{ Name = 'finest_2px'; PixelError = 2; ErrorLOD = 0; CacheMiB = 1024; Morph = 1 }
)

function Read-Number([string]$Log, [string]$Pattern) {
    $value = [regex]::Match($Log, $Pattern)
    if (-not $value.Success) { return $null }
    return [double]::Parse($value.Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture)
}

foreach ($index in $Stages) {
    if ($index -lt 0 -or $index -ge $presets.Count) { throw "Unknown stage $index" }
    $stage = $presets[$index]
    $name = "${Prefix}_${index}_$($stage.Name)"
    $commands = "viewmode lit, voxel.Horizon 1, voxel.Horizon.PixelError $($stage.PixelError), voxel.Horizon.ErrorLOD $($stage.ErrorLOD), voxel.Horizon.CacheMiB $($stage.CacheMiB), voxel.Horizon.Morph $($stage.Morph)"
    $before = (Get-FileHash -LiteralPath $binary -Algorithm SHA256).Hash
    & "$PSScriptRoot/../playtest_capture.ps1" -Name $name -Commands $commands -Settle $Settle -WaitMinutes 10 -TimeoutSeconds 240 -Options '-unattended -dx12 -NoDebugExecBindings -VoxelPlaytestCamera=64,340,64,70,-25 -VoxelPlaytestLoadingFrames'
    $after = (Get-FileHash -LiteralPath $binary -Algorithm SHA256).Hash
    $path = Join-Path $project "Saved/Logs/Capture_$name.log"
    $log = Get-Content -LiteralPath $path -Raw
    $launchHash = [regex]::Match($log, 'VoxelCaptureBinary=([A-Fa-f0-9]{64})')
    if ($launchHash.Success) { $before = $launchHash.Groups[1].Value.ToUpperInvariant() }
    $record = [pscustomobject]@{
        Stage = $index; Name = $stage.Name; Commands = $commands; Binary = $before; BinaryUnchanged = $before -eq $after
        FPS = Read-Number $log '([\d.]+) FPS average'
        GPUms = Read-Number $log 'Average GPU frametime: ([\d.]+) ms'
        RenderMs = Read-Number $log 'Average RenderThread frametime: ([\d.]+) ms'
        GameMs = Read-Number $log 'Average GameThread frametime: ([\d.]+) ms'
        RawSections = Read-Number $log 'Meshing (\d+) sections'
        CoverageSeconds = Read-Number $log 'Horizon coverage ready: [^\r\n]*, ([\d.]+) seconds'
        MaterialFallback = $log.Contains('Default Material will be used')
        SM6 = $log.Contains('shaderplatform="PCD3D_SM6"')
        Workload = @([regex]::Matches($log, '(?:Detail workload|Horizon workload|Horizon disk cache):[^\r\n]*') | ForEach-Object { $_.Value })
        Weather = @([regex]::Matches($log, 'Weather rows:[^\r\n]*') | ForEach-Object { $_.Value })
        Log = $path; Screenshot = (Join-Path $project "Saved/Screenshots/Captures/$name/$name.png")
    }
    $records.Add($record)
    $summaryDirectory = Join-Path $project "Saved/Diagnostics/Horizon/$Prefix"
    [void][IO.Directory]::CreateDirectory($summaryDirectory)
    $records | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $summaryDirectory 'summary.json')
}
$records | Select-Object Stage, Name, FPS, GPUms, RenderMs, GameMs, RawSections, MaterialFallback, BinaryUnchanged | Format-Table -AutoSize
