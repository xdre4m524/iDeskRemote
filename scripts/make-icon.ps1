# Builds the app's artwork from iDeskRemotelogo.png (a wide wordmark on transparency):
#   app\assets\logo.png  the wordmark cropped to its ink, for the control panel header
#   app\assets\app.ico   a square icon: the logo's own "iD" on a white rounded tile,
#                        because the full wordmark is unreadable at icon sizes
# Run again whenever the logo file changes, then rebuild.
param([string]$Logo = "$(Split-Path -Parent $PSScriptRoot)\iDeskRemotelogo.png")

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent $PSScriptRoot
$assets = "$root\app\assets"
New-Item -ItemType Directory -Force $assets | Out-Null

$source = New-Object System.Drawing.Bitmap $Logo
$width = $source.Width; $height = $source.Height
$area = New-Object System.Drawing.Rectangle 0, 0, $width, $height
$data = $source.LockBits($area, [System.Drawing.Imaging.ImageLockMode]::ReadOnly,
    [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$pixels = New-Object byte[] ($data.Stride * $height)
[System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $pixels, 0, $pixels.Length)
$source.UnlockBits($data)

# Solid ink only (alpha > 128), so the soft halo around the letters is ignored.
$columnInk = New-Object bool[] $width
$top = $height; $bottom = -1
for ($y = 0; $y -lt $height; $y++) {
    $row = $y * $data.Stride
    for ($x = 0; $x -lt $width; $x++) {
        if ($pixels[$row + $x * 4 + 3] -gt 128) {
            $columnInk[$x] = $true
            if ($y -lt $top) { $top = $y }
            if ($y -gt $bottom) { $bottom = $y }
        }
    }
}
# Letters are the runs of inked columns.
$letters = @(); $start = -1
for ($x = 0; $x -le $width; $x++) {
    $ink = $x -lt $width -and $columnInk[$x]
    if ($ink -and $start -lt 0) { $start = $x }
    if (-not $ink -and $start -ge 0) { $letters += , @($start, ($x - 1)); $start = -1 }
}
if ($letters.Count -lt 2) { throw "Could not find separate letters in $Logo" }
$left = $letters[0][0]; $right = $letters[-1][1]
Write-Host "ink box: x $left..$right, y $top..$bottom; letters: $($letters.Count)"

function New-Canvas([int]$w, [int]$h) {
    $bitmap = New-Object System.Drawing.Bitmap $w, $h, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    return $bitmap, $graphics
}

# 1. Wordmark, cropped with a small margin and scaled to at most 640 px wide.
$margin = [int](($bottom - $top) * 0.12)
$crop = New-Object System.Drawing.Rectangle ($left - $margin), ($top - $margin),
    ($right - $left + 1 + 2 * $margin), ($bottom - $top + 1 + 2 * $margin)
$scale = [Math]::Min(1.0, 640.0 / $crop.Width)
$bitmap, $graphics = New-Canvas ([int]($crop.Width * $scale)) ([int]($crop.Height * $scale))
$graphics.DrawImage($source, (New-Object System.Drawing.Rectangle 0, 0, $bitmap.Width, $bitmap.Height),
    $crop, [System.Drawing.GraphicsUnit]::Pixel)
$graphics.Dispose()
$bitmap.Save("$assets\logo.png", [System.Drawing.Imaging.ImageFormat]::Png)
Write-Host "logo.png $($bitmap.Width)x$($bitmap.Height)"
$bitmap.Dispose()

# 2. Icon: the first two letters ("iD") on a white rounded tile.
$markLeft = $letters[0][0]; $markRight = $letters[1][1]
$mark = New-Object System.Drawing.Rectangle $markLeft, $top, ($markRight - $markLeft + 1), ($bottom - $top + 1)
$images = @()
foreach ($size in 256, 64, 48, 32, 24, 16) {
    $bitmap, $graphics = New-Canvas $size $size
    $inset = [Math]::Max(0.5, $size / 32.0)
    $radius = $size * 0.22
    $tile = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = 2 * $radius; $edge = $size - $inset
    $tile.AddArc($inset, $inset, $d, $d, 180, 90)
    $tile.AddArc($edge - $d, $inset, $d, $d, 270, 90)
    $tile.AddArc($edge - $d, $edge - $d, $d, $d, 0, 90)
    $tile.AddArc($inset, $edge - $d, $d, $d, 90, 90)
    $tile.CloseFigure()
    $graphics.FillPath([System.Drawing.Brushes]::White, $tile)
    # Small sizes need the letters larger to stay readable.
    $fill = if ($size -le 24) { 0.74 } else { 0.64 }
    $fit = [Math]::Min($size * $fill / $mark.Width, $size * $fill / $mark.Height)
    $w = $mark.Width * $fit; $h = $mark.Height * $fit
    $graphics.DrawImage($source, (New-Object System.Drawing.RectangleF (($size - $w) / 2), (($size - $h) / 2), $w, $h),
        (New-Object System.Drawing.RectangleF $mark.X, $mark.Y, $mark.Width, $mark.Height),
        [System.Drawing.GraphicsUnit]::Pixel)
    $graphics.Dispose()
    $stream = New-Object System.IO.MemoryStream
    $bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
    if ($size -eq 256) { $bitmap.Save("$assets\app-256.png", [System.Drawing.Imaging.ImageFormat]::Png) }
    $bitmap.Dispose()
    $images += , @($size, $stream.ToArray())
}
$source.Dispose()

# ICO container with PNG-compressed entries.
$out = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter $out
$writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]$images.Count)
$offset = 6 + 16 * $images.Count
foreach ($image in $images) {
    $size = $image[0]; $bytes = $image[1]
    $writer.Write([byte]($size % 256)); $writer.Write([byte]($size % 256))  # 0 means 256
    $writer.Write([byte]0); $writer.Write([byte]0)
    $writer.Write([uint16]1); $writer.Write([uint16]32)
    $writer.Write([uint32]$bytes.Length); $writer.Write([uint32]$offset)
    $offset += $bytes.Length
}
foreach ($image in $images) { $writer.Write([byte[]]$image[1]) }
$writer.Flush()
[System.IO.File]::WriteAllBytes("$assets\app.ico", $out.ToArray())
Write-Host "app.ico $($out.Length) bytes, sizes: $(($images | ForEach-Object { $_[0] }) -join ', ')"
