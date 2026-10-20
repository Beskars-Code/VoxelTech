param(
    [ValidateSet('Capture', 'Compare')]
    [string]$Action = 'Capture',
    [string]$SnapshotPath = '',
    # Only sections players edited: what `worldgen --rebuild` must leave alone. Its own default file,
    # so a full capture is never compared as an edited-only one.
    [switch]$EditedOnly
)
if (-not $SnapshotPath) {
    $file = if ($EditedOnly) { 'edited-sections-before.json' } else { 'sections-before.json' }
    $SnapshotPath = "$PSScriptRoot/../Saved/Worldgen/$file"
}

$ErrorActionPreference = 'Stop'

function Add-RowHashes($Hashes, $Sha, [string]$Sql, [string]$Prefix) {
    $json = & spacetime sql --server local --format json voxeltech $Sql
    if ($LASTEXITCODE -ne 0) { throw 'Could not read server sections.' }
    $query = $json | ConvertFrom-Json
    foreach ($row in $query[0].rows) {
        $key = '{0}:{1}:{2}:{3}' -f $row[1], $row[2], $row[3], $row[4]
        $bytes = [System.Text.Encoding]::UTF8.GetBytes($Prefix + ($row | ConvertTo-Json -Compress -Depth 8))
        $Hashes[$key] = [System.BitConverter]::ToString($Sha.ComputeHash($bytes)).Replace('-', '')
    }
}

function Read-SectionHashes {
    $hashes = @{}
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        # The public `section` table, unpacked (edited sections; an old save also has its generated ones here). Its
        # hashes carry no prefix, so a manifest captured before packing existed still compares. A conversion to
        # packed sections moves rows to the other table, so do not compare across it.
        $sql = 'SELECT id, world_id, chunk_x, chunk_z, level, blocks, edited, facings, parts FROM section'
        if ($EditedOnly) { $sql += ' WHERE edited = true' }
        Add-RowHashes $hashes $sha $sql ''
        # Generated land is packed in the private `generated_section` table (the CLI reads it as the server
        # owner). A position has a row in one table at most, so the keys never collide; the prefix keeps a
        # packed row and an unpacked row of one position from ever hashing alike.
        if (-not $EditedOnly) {
            Add-RowHashes $hashes $sha 'SELECT id, world_id, chunk_x, chunk_z, level, packed, parts FROM generated_section' 'generated:'
        }
    }
    finally { $sha.Dispose() }
    return $hashes
}

function Compare-Sections($Current, [string]$Path) {
    $before = Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json
    $count = @($before.PSObject.Properties).Count
    $changed = @($before.PSObject.Properties | Where-Object { $Current[$_.Name] -ne $_.Value })
    if ($changed.Count -gt 0) {
        throw ('Existing sections changed or disappeared: ' + (($changed | Select-Object -First 8 -ExpandProperty Name) -join ', '))
    }
    Write-Output ('Preserved all {0} existing sections; {1} new sections.' -f $count, ($Current.Count - $count))
}

$sections = Read-SectionHashes
if ($Action -eq 'Compare') {
    Compare-Sections $sections $SnapshotPath
}
else {
    $directory = Split-Path -Parent $SnapshotPath
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    $sections | ConvertTo-Json | Set-Content -LiteralPath $SnapshotPath -Encoding UTF8
    Write-Output ('Captured {0} sections in {1}' -f $sections.Count, $SnapshotPath)
}
