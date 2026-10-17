# Lists only Explorer windows below this project's FPS report directory.
# Add -Close to save their paths and close those windows normally.
param([switch]$Close)

$ErrorActionPreference = 'Stop'

function Get-BenchmarkPath($Browser, [string]$ReportRoot) {
    try {
        if ([System.IO.Path]::GetFileName($Browser.FullName) -ine 'explorer.exe') { return $null }
        $folder = $Browser.Document.Folder.Self
        if (-not $folder.IsFileSystem) { return $null }
        $path = [System.IO.Path]::GetFullPath($folder.Path)
        if (-not $path.StartsWith($ReportRoot, [System.StringComparison]::OrdinalIgnoreCase)) { return $null }
        return $path
    } catch {
        # A window may close or navigate while Shell.Application enumerates it.
        return $null
    }
}

function Close-BenchmarkWindows($Windows, [string]$ReportRoot, [string]$ProjectRoot) {
    $diagnostics = Join-Path $ProjectRoot 'Saved\Diagnostics\BenchmarkWindows'
    New-Item -ItemType Directory -Path $diagnostics -Force | Out-Null
    $stamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfffZ')
    $manifest = Join-Path $diagnostics "$stamp.json"
    [ordered]@{
        CreatedUtc = [DateTime]::UtcNow.ToString('o')
        ReportRoot = $ReportRoot
        Windows = @($Windows | Select-Object Handle, Path)
    } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifest -Encoding UTF8
    Write-Output "Manifest: $manifest"

    $closed = 0
    foreach ($window in $Windows) {
        if ((Get-BenchmarkPath $window.Browser $ReportRoot) -ine $window.Path) {
            Write-Output "Skipped changed window: $($window.Path)"
            continue
        }
        try {
            $window.Browser.Quit()
            $closed++
        } catch {
            Write-Warning "Could not close $($window.Path): $($_.Exception.Message)"
        }
    }
    Write-Output "Normal close requests: $closed"
}

$projectRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$reportRoot = [System.IO.Path]::GetFullPath((Join-Path $projectRoot 'Saved\Profiling\FPSChartStats')) +
    [System.IO.Path]::DirectorySeparatorChar
$shell = New-Object -ComObject Shell.Application
$eligible = @(
    foreach ($browser in $shell.Windows()) {
        $path = Get-BenchmarkPath $browser $reportRoot
        if ($path) {
            [pscustomobject]@{ Browser = $browser; Handle = $browser.HWND; Path = $path }
        }
    }
)

Write-Output "Eligible root: $reportRoot"
Write-Output "Eligible windows: $($eligible.Count)"
foreach ($window in $eligible) { Write-Output $window.Path }
if ($Close) { Close-BenchmarkWindows $eligible $reportRoot $projectRoot }
