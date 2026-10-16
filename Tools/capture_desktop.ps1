# Capture the desktop only when the owner explicitly asks for it.
# Uses GDI rather than DirectX so it also works during graphics-device failures.
param([Parameter(Mandatory = $true)][string]$OutputPath)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$desktopBounds = [System.Windows.Forms.SystemInformation]::VirtualScreen
$desktopImage = [System.Drawing.Bitmap]::new($desktopBounds.Width, $desktopBounds.Height)
$desktopGraphics = [System.Drawing.Graphics]::FromImage($desktopImage)
try {
    $desktopGraphics.CopyFromScreen($desktopBounds.Location, [System.Drawing.Point]::Empty, $desktopBounds.Size)
    $destination = [System.IO.Path]::GetFullPath($OutputPath)
    [System.IO.Directory]::CreateDirectory([System.IO.Path]::GetDirectoryName($destination)) | Out-Null
    $desktopImage.Save($destination, [System.Drawing.Imaging.ImageFormat]::Png)
    Write-Output $destination
} finally {
    $desktopGraphics.Dispose()
    $desktopImage.Dispose()
}
