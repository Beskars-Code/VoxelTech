# Prints a launch preset's console commands joined for -ExecCmds ("r.VSync 0, t.MaxFPS 0"). A preset is
# Tools\presets\<name>.txt: one console command per line, # starts a comment. A new preset is a new file.
#   $commands = & "$PSScriptRoot\presets\read_preset.ps1" -Name performance
param([Parameter(Mandatory = $true)][string]$Name)

$path = Join-Path $PSScriptRoot "$Name.txt"
if (-not (Test-Path -LiteralPath $path)) {
    $names = (Get-ChildItem -LiteralPath $PSScriptRoot -Filter *.txt).BaseName -join ', '
    throw "No preset '$Name' (there are: $names)"
}
$lines = Get-Content -LiteralPath $path | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith('#') }
@($lines) -join ', '
