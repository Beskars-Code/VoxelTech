# Puts screenshots side by side in one smaller PNG, each with its file name, to compare looks at a glance
# (before and after a change, or captures against reference pictures).
#   powershell -File Tools\diagnostics\contact_sheet.ps1 -Images a.png,b.png,c.png -Output sheet.png -Columns 2 -Width 960
# Each picture is scaled to -Width pixels wide; rows follow the order given. Relative paths start from the current
# location. -Crop "x,y,width,height" (pixels of the originals) shows only that part of each, to compare small details
# such as banding at full size.
param(
    [Parameter(Mandatory = $true)][string[]]$Images,
    [Parameter(Mandatory = $true)][string]$Output,
    [int]$Columns = 2,
    [int]$Width = 960,
    [string]$Crop = ""
)

Add-Type -AssemblyName System.Drawing

# With -File, a list arrives as one string: "a.png,b.png".
$paths = @($Images | ForEach-Object { $_ -split ',' } | Where-Object { $_ } |
    ForEach-Object { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($_) })
$target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)

$pictures = foreach ($path in $paths) {
    $picture = [System.Drawing.Image]::FromFile($path)
    if (-not $Crop) { $picture; continue }
    $x, $y, $w, $h = $Crop -split ',' | ForEach-Object { [int]$_ }
    $part = ([System.Drawing.Bitmap]$picture).Clone((New-Object System.Drawing.Rectangle $x, $y, $w, $h), $picture.PixelFormat)
    $picture.Dispose()
    $part
}
$label = 22
$cellHeight = [int](($pictures | ForEach-Object { $Width * $_.Height / $_.Width } | Measure-Object -Maximum).Maximum) + $label
$rows = [math]::Ceiling($pictures.Count / $Columns)
$sheet = New-Object System.Drawing.Bitmap ($Width * $Columns), ($cellHeight * $rows)
$canvas = [System.Drawing.Graphics]::FromImage($sheet)
$canvas.Clear([System.Drawing.Color]::FromArgb(24, 24, 28))
$canvas.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
$font = New-Object System.Drawing.Font 'Segoe UI', 11
$ink = [System.Drawing.Brushes]::White

for ($i = 0; $i -lt $pictures.Count; $i++) {
    $x = ($i % $Columns) * $Width
    $y = [math]::Floor($i / $Columns) * $cellHeight
    $height = [int]($Width * $pictures[$i].Height / $pictures[$i].Width)
    $canvas.DrawString([System.IO.Path]::GetFileNameWithoutExtension($paths[$i]), $font, $ink, $x + 6, $y + 2)
    $canvas.DrawImage($pictures[$i], $x, $y + $label, $Width, $height)
}

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
$sheet.Save($target, [System.Drawing.Imaging.ImageFormat]::Png)
$canvas.Dispose(); $sheet.Dispose(); $pictures | ForEach-Object { $_.Dispose() }
"sheet: $Output"
