# Builds and runs a windowless D3D12 device/queue diagnostic, without Unreal.
$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$buildRoot = Join-Path $projectRoot 'Saved\Diagnostics\GpuDeviceProbe'
New-Item -ItemType Directory -Path $buildRoot -Force | Out-Null
$source = Join-Path $PSScriptRoot 'GpuDeviceProbe.cpp'
$executable = Join-Path $buildRoot 'GpuDeviceProbe.exe'
$object = Join-Path $buildRoot 'GpuDeviceProbe.obj'
$developerCommand = 'Z:\VisualStudio\BuildTools2022\Common7\Tools\VsDevCmd.bat'
$compile = "call `"$developerCommand`" -no_logo -arch=x64 -host_arch=x64 >nul && " +
    "cl /nologo /W4 /WX /EHsc /std:c++17 /O2 /MD /utf-8 `"$source`" /Fo`"$object`" /Fe`"$executable`" d3d12.lib dxgi.lib"
& $env:ComSpec /d /s /c $compile
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $executable
exit $LASTEXITCODE
