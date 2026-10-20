<#
Read-only look at the local SpacetimeDB's own metrics (http://127.0.0.1:3000/v1/metrics, no login). It calls no
reducer and no SQL, so it is safe to run while players are in the game.

  -Mode Window  (default) Over -Seconds, per reducer: calls, how long a call waited before it ran, how long it ran,
                and how long its transaction took. A call that waits seconds while it runs in milliseconds means
                the database was locked, usually by a snapshot (it holds the write lock while it writes).
  -Mode Totals  The same waits and run times as histograms since the server started (calls at or under each
                bound), plus how long snapshots took.
  -Mode Watch   Every -Every seconds for -Minutes: committed reducer transactions, the newest commit-log segment's
                size and the newest snapshot folder under .spacetime-data\replicas\<replica>. A segment that
                fills starts a snapshot; a flat transaction count while report_location calls start means a lock.

The metrics cover every database on the server. The script picks the one with the most report_location calls (the
voxeltech database) and prints its identity prefix; -Database <identity prefix> picks another. -Replica is the
replica folder number; by default the one with the newest commit log.
#>
param(
    [ValidateSet('Window', 'Totals', 'Watch')]
    [string]$Mode = 'Window',
    [int]$Seconds = 20,
    [double]$Minutes = 25,
    [int]$Every = 5,
    [string]$Replica = '',
    [string]$Database = '',
    [string]$MetricsUrl = 'http://127.0.0.1:3000/v1/metrics'
)

$ErrorActionPreference = 'Stop'
$invariant = [System.Globalization.CultureInfo]::InvariantCulture
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path

# Every metric line as @{ Name; Labels (hashtable); Value }.
function Read-Metrics {
    $text = (Invoke-WebRequest -UseBasicParsing -Uri $MetricsUrl -TimeoutSec 30).Content
    $samples = New-Object System.Collections.Generic.List[object]
    foreach ($line in $text -split "`n") {
        if ($line -notmatch '^(spacetime_\w+)\{([^}]*)\} (\S+)\s*$') { continue }
        $value = 0.0
        if (-not [double]::TryParse($matches[3], [System.Globalization.NumberStyles]::Float, $invariant, [ref]$value)) { continue }
        $labels = @{}
        foreach ($pair in [regex]::Matches($matches[2], '(\w+)="([^"]*)"')) { $labels[$pair.Groups[1].Value] = $pair.Groups[2].Value }
        $samples.Add([pscustomobject]@{ Name = $matches[1]; Labels = $labels; Value = $value })
    }
    , $samples
}

# The database whose report_location is called most; falls back to the one with most reducer calls.
function Find-Database($samples) {
    if ($Database) {
        $match = $samples | Where-Object { $_.Labels['db'] -like "$Database*" } | Select-Object -First 1
        if (-not $match) { throw "No metrics for a database starting with '$Database'." }
        return $match.Labels['db']
    }
    $best = ''; $bestCount = -1.0
    foreach ($tier in 'report_location', '') {
        $counts = @{}
        foreach ($s in $samples) {
            if ($s.Name -ne 'spacetime_reducer_wait_time_sec_count' -or -not $s.Labels.ContainsKey('db')) { continue }
            $reducer = $s.Labels['reducer']
            if ($tier -and $reducer -ne $tier) { continue }
            if (-not $tier -and $reducer -like '<*') { continue }
            $counts[$s.Labels['db']] = [double]$counts[$s.Labels['db']] + $s.Value
        }
        foreach ($db in $counts.Keys) { if ($counts[$db] -gt $bestCount) { $best = $db; $bestCount = $counts[$db] } }
        if ($bestCount -gt 0) { break }
    }
    if (-not $best) { throw 'The metrics list no database that has run a reducer yet. A restarted server reads its latest snapshot first (minutes for a big one): try again when it answers.' }
    $best
}

# name|label=value|... -> value, for one database, so two reads can be subtracted.
function Index-Samples($samples, [string]$db) {
    $index = @{}
    foreach ($s in $samples) {
        if ($s.Labels.ContainsKey('db') -and $s.Labels['db'] -ne $db) { continue }
        $parts = $s.Labels.Keys | Where-Object { $_ -ne 'db' } | Sort-Object | ForEach-Object { "$_=$($s.Labels[$_])" }
        $index["$($s.Name)|$($parts -join '|')"] = $s.Value
    }
    $index
}

function Get-Delta($after, $before, [string]$key) {
    $new = [double]$after[$key]
    $old = if ($before.ContainsKey($key)) { [double]$before[$key] } else { 0.0 }
    $new - $old
}

# Cumulative histogram of one family and reducer: "<=le:n ..." from the bucket lines.
function Format-Histogram($index, [string]$family, [string]$reducer, [string]$txnType) {
    $prefix = "${family}_bucket|"
    $buckets = foreach ($key in $index.Keys) {
        if (-not $key.StartsWith($prefix)) { continue }
        if ($key -notmatch "(^|\|)reducer=$([regex]::Escape($reducer))(\||$)") { continue }
        if ($txnType -and $key -notmatch "txn_type=$txnType(\||$)") { continue }
        if ($key -notmatch 'le=([^|]+)') { continue }
        $le = $matches[1]
        $sortKey = if ($le -eq '+Inf') { [double]::PositiveInfinity } else { [double]::Parse($le, $invariant) }
        [pscustomobject]@{ Le = $le; Sort = $sortKey; N = $index[$key] }
    }
    ($buckets | Sort-Object Sort | ForEach-Object { "<=$($_.Le):$($_.N)" }) -join ' '
}

function Show-Window {
    $firstRead = Read-Metrics
    $db = Find-Database $firstRead
    $before = Index-Samples $firstRead $db
    "Database $($db.Substring(0, 12)) (most report_location calls); window $Seconds s"
    Start-Sleep -Seconds $Seconds
    $after = Index-Samples (Read-Metrics) $db

    $reducers = $after.Keys | Where-Object { $_ -like 'spacetime_reducer_wait_time_sec_count|*' } | ForEach-Object { ($_ -split '=', 2)[1] }
    $rows = foreach ($reducer in $reducers) {
        $calls = Get-Delta $after $before "spacetime_reducer_wait_time_sec_count|reducer=$reducer"
        if ($calls -le 0) { continue }
        $waitSum = Get-Delta $after $before "spacetime_reducer_wait_time_sec_sum|reducer=$reducer"
        $runKey = "spacetime_reducer_plus_query_duration_sec_sum|reducer=$reducer"
        $runCalls = Get-Delta $after $before "spacetime_reducer_plus_query_duration_sec_count|reducer=$reducer"
        $runSum = Get-Delta $after $before $runKey
        $txnKey = "spacetime_txn_elapsed_time_sec_%|reducer=$reducer|txn_type=Reducer"
        $txnCalls = Get-Delta $after $before ($txnKey -replace '%', 'count')
        $txnSum = Get-Delta $after $before ($txnKey -replace '%', 'sum')
        # Calls that waited over 1 s: calls minus the calls at or under the largest bound of 1 s or less.
        $bound = ($after.Keys | Where-Object { $_ -like "spacetime_reducer_wait_time_sec_bucket|le=*|reducer=$reducer" } |
            ForEach-Object { $le = ($_ -split 'le=')[1].Split('|')[0]; if ($le -ne '+Inf') { [double]::Parse($le, $invariant) } } |
            Where-Object { $_ -le 1 } | Measure-Object -Maximum).Maximum
        $over = $null
        if ($null -ne $bound) {
            $le = $bound.ToString('0.######', $invariant)
            $over = $calls - (Get-Delta $after $before "spacetime_reducer_wait_time_sec_bucket|le=$le|reducer=$reducer")
        }
        [pscustomobject]@{
            Reducer = $reducer
            Calls = $calls
            WaitAvgMs = [math]::Round(1000 * $waitSum / $calls, 2)
            WaitOver1s = $over
            RunAvgMs = if ($runCalls -gt 0) { [math]::Round(1000 * $runSum / $runCalls, 2) } else { $null }
            TxnAvgMs = if ($txnCalls -gt 0) { [math]::Round(1000 * $txnSum / $txnCalls, 2) } else { $null }
            RunMsPerSec = [math]::Round(1000 * $runSum / $Seconds, 1)
        }
    }
    if (-not $rows) { 'No reducer ran in the window.' }
    else { $rows | Sort-Object RunMsPerSec -Descending | Format-Table -AutoSize | Out-String -Width 200 }

    'Gauges now:'
    foreach ($key in $after.Keys | Where-Object { $_ -match '^spacetime_(total_incoming_queue_length|total_outgoing_queue_length|subscription_send_queue_length)\|' } | Sort-Object) {
        "  $key = $($after[$key])"
    }
    'Counters changed in the window:'
    $counters = '^spacetime_(num_bytes_sent_to_clients_total|snapshot_creation_time_total_sec_(count|sum)|num_txns_total|scheduled_function_delay_seconds_(sum|count))\|'
    foreach ($key in $after.Keys | Where-Object { $_ -match $counters } | Sort-Object) {
        $delta = Get-Delta $after $before $key
        if ($delta -ne 0) { "  $key +$delta" }
    }
}

function Show-Totals {
    $samples = Read-Metrics
    $db = Find-Database $samples
    $index = Index-Samples $samples $db
    "Database $($db.Substring(0, 12)); totals since the server started (calls at or under each bound, in seconds)"
    $names = $index.Keys | Where-Object { $_ -like 'spacetime_reducer_wait_time_sec_count|*' } |
        ForEach-Object { ($_ -split '=', 2)[1] } | Where-Object { $index["spacetime_reducer_wait_time_sec_count|reducer=$_"] -gt 0 -and $_ -notlike '<*' }
    $top = $names | Sort-Object { -$index["spacetime_reducer_plus_query_duration_sec_sum|reducer=$_"] } | Select-Object -First 12
    foreach ($family in 'spacetime_reducer_wait_time_sec', 'spacetime_reducer_plus_query_duration_sec') {
        "== $family"
        foreach ($reducer in $top) {
            $count = $index["${family}_count|reducer=$reducer"]
            if (-not $count) { continue }
            '  {0} total={1} sum={2}s' -f $reducer, $count, [math]::Round($index["${family}_sum|reducer=$reducer"], 2)
            '    ' + (Format-Histogram $index $family $reducer '')
        }
    }
    '== snapshots'
    foreach ($key in $index.Keys | Where-Object { $_ -match '^spacetime_snapshot_(creation|compression)_time_(total|inner|fsync)_sec_(sum|count)\|' } | Sort-Object) {
        "  $key = $($index[$key])"
    }
}

function Find-ReplicaPath {
    $replicas = Join-Path $projectRoot '.spacetime-data\replicas'
    if ($Replica) { return Join-Path $replicas $Replica }
    $newest = Get-ChildItem $replicas -Directory | ForEach-Object {
        $log = Get-ChildItem (Join-Path $_.FullName 'clog') -Filter *.stdb.log -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
        if ($log) { [pscustomobject]@{ Path = $_.FullName; Time = $log.LastWriteTime } }
    } | Sort-Object Time | Select-Object -Last 1
    if (-not $newest) { throw "No replica with a commit log under $replicas." }
    $newest.Path
}

# Reducer transactions committed, and report_location calls started, for one database.
function Get-Committed($db) {
    $index = Index-Samples (Read-Metrics) $db
    $txns = 0.0
    foreach ($key in $index.Keys | Where-Object { $_ -like 'spacetime_num_txns_total|*' }) {
        if ($key -match 'committed=true' -and $key -match 'txn_type=Reducer') { $txns += $index[$key] }
    }
    [pscustomobject]@{ Txns = $txns; LocationStarted = [double]$index['spacetime_reducer_wait_time_sec_count|reducer=report_location'] }
}

function Show-Watch {
    $replicaPath = Find-ReplicaPath
    $db = Find-Database (Read-Metrics)
    "Database $($db.Substring(0, 12)); replica $(Split-Path -Leaf $replicaPath); every $Every s for $Minutes min"
    $previous = Get-Committed $db
    $end = (Get-Date).AddMinutes($Minutes)
    while ((Get-Date) -lt $end) {
        Start-Sleep -Seconds $Every
        $now = Get-Committed $db
        $segment = Get-ChildItem (Join-Path $replicaPath 'clog') -Filter *.stdb.log -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -Last 1
        $snapshot = Get-ChildItem (Join-Path $replicaPath 'snapshots') -Filter *.snapshot_dir -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -Last 1
        $lock = (Get-ChildItem (Join-Path $replicaPath 'snapshots') -Filter *.lock -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -Last 1).Name
        '{0:HH:mm:ss} segment {1} {2,7:N0} MB | newest snapshot {3} | newest lock {4} | reducer txns committed +{5} | report_location started +{6}' -f
            (Get-Date), $segment.BaseName.Split('.')[0].TrimStart('0'), ($segment.Length / 1MB), ($snapshot.Name -replace ".snapshot_dir$", "").TrimStart('0'), $lock,
            ($now.Txns - $previous.Txns), ($now.LocationStarted - $previous.LocationStarted)
        $previous = $now
    }
}

switch ($Mode) {
    'Window' { Show-Window }
    'Totals' { Show-Totals }
    'Watch' { Show-Watch }
}
