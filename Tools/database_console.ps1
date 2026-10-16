# Runs in a separate hidden PowerShell process. The caller holds VoxelTech.PlaytestCapture.
# Inspect first; -Shutdown sends Ctrl+C only to an exact, revalidated console membership.
param(
    [Parameter(Mandatory)][int]$ServerPid,
    [Parameter(Mandatory)][datetime]$ExpectedStartUtc,
    [Parameter(Mandatory)][string]$ExpectedExecutable,
    [Parameter(Mandatory)][int[]]$ExpectedConsolePids,
    [switch]$Shutdown
)

$ErrorActionPreference = 'Stop'

function Assert-ServerIdentity {
    $server = Get-CimInstance Win32_Process -Filter "ProcessId = $ServerPid"
    if ($null -eq $server) { throw "Server $ServerPid no longer exists" }
    if ($server.ExecutablePath -ine $ExpectedExecutable) { throw 'Server executable changed' }
    if ($server.CreationDate.ToUniversalTime() -ne $ExpectedStartUtc.ToUniversalTime()) {
        throw 'Server start time changed'
    }
}

Assert-ServerIdentity
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class VoxelDatabaseConsole {
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool FreeConsole();
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool AttachConsole(uint processId);
    [DllImport("kernel32.dll", SetLastError = true)] public static extern uint GetConsoleProcessList([Out] uint[] processes, uint count);
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool SetConsoleCtrlHandler(IntPtr handler, bool add);
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool GenerateConsoleCtrlEvent(uint eventType, uint processGroup);
}
'@

function Get-VerifiedConsoleMembers {
    $members = [uint32[]]::new(64)
    $count = [VoxelDatabaseConsole]::GetConsoleProcessList($members, $members.Length)
    if ($count -eq 0) { throw 'Could not read console membership' }
    if ($count -gt $members.Length) { throw 'Console membership exceeds inspection capacity' }
    $members = @($members | Select-Object -First $count)
    $unexpected = @($members | Where-Object { $_ -ne $PID -and $_ -notin $ExpectedConsolePids })
    if ($unexpected.Count -gt 0) { throw "Unknown console members: $($unexpected -join ', ')" }
    if ($ServerPid -notin $members) { throw 'Server is absent from its console' }
    return $members
}

function Send-DatabaseShutdown {
    Assert-ServerIdentity
    $null = Get-VerifiedConsoleMembers
    if (-not [VoxelDatabaseConsole]::SetConsoleCtrlHandler([IntPtr]::Zero, $true)) {
        throw 'Could not protect the helper from its Ctrl+C signal'
    }
    if (-not [VoxelDatabaseConsole]::GenerateConsoleCtrlEvent(0, 0)) {
        throw "Ctrl+C failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
}

$null = [VoxelDatabaseConsole]::FreeConsole()
$attached = [VoxelDatabaseConsole]::AttachConsole($ServerPid)
if (-not $attached) {
    throw "Cannot attach to server console: Win32 $([Runtime.InteropServices.Marshal]::GetLastWin32Error()); no signal sent"
}
try {
    $members = @(Get-VerifiedConsoleMembers)
    if ($Shutdown) { Send-DatabaseShutdown }
    [ordered]@{
        Utc = [DateTime]::UtcNow.ToString('o')
        ServerPid = $ServerPid
        ConsoleMembers = $members
        ShutdownRequested = [bool]$Shutdown
    } | ConvertTo-Json -Depth 3
} finally {
    $null = [VoxelDatabaseConsole]::FreeConsole()
}
