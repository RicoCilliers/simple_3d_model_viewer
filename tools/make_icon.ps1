<#
.SYNOPSIS
    Build the Windows icon set and the embedded window-icon pixels from a PNG.

.DESCRIPTION
    Takes resources/icon-source.png and produces

      * resources/viewer.ico       - multi-size icon embedded into the .exe
      * src/WindowIconData.{h,cpp} - 64x64 RGBA pixels for the window icon,
        i.e. the title bar, Alt+Tab and taskbar entry of the running app

    Only System.Drawing is used, so no extra tooling has to be installed.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tools\make_icon.ps1
#>
param(
    [string]$Source = (Join-Path $PSScriptRoot '..\resources\icon-source.png'),
    [string]$IcoPath = (Join-Path $PSScriptRoot '..\resources\viewer.ico'),
    [string]$HeaderPath = (Join-Path $PSScriptRoot '..\src\WindowIconData.h'),
    [string]$CppPath = (Join-Path $PSScriptRoot '..\src\WindowIconData.cpp'),
    [int]$WindowIconSize = 64,
    # 16-64 are written as uncompressed 32-bit bitmaps, larger ones as PNG
    # entries, which is the most compatible mix for Explorer and shortcuts
    [int[]]$IcoSizes = @(16, 24, 32, 48, 64, 128, 256)
)

Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = 'Stop'

function Resize-Icon([System.Drawing.Bitmap]$source, [int]$size) {
    $bitmap = New-Object System.Drawing.Bitmap($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
    $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $graphics.DrawImage($source, (New-Object System.Drawing.Rectangle(0, 0, $size, $size)))
    $graphics.Dispose()
    return $bitmap
}

# Returns the raw pixels of a 32bpp ARGB bitmap: BGRA per pixel, rows top-down
function Get-Pixels([System.Drawing.Bitmap]$bitmap) {
    $rect = New-Object System.Drawing.Rectangle(0, 0, $bitmap.Width, $bitmap.Height)
    $locked = $bitmap.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly,
        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $bytes = New-Object byte[] ($locked.Stride * $bitmap.Height)
    [System.Runtime.InteropServices.Marshal]::Copy($locked.Scan0, $bytes, 0, $bytes.Length)
    $bitmap.UnlockBits($locked)
    return [pscustomobject]@{ Bytes = $bytes; Stride = $locked.Stride }
}

# One image inside the .ico: either a PNG blob or a 32-bit DIB with AND mask
function ConvertTo-IcoImage([System.Drawing.Bitmap]$bitmap, [bool]$asPng) {
    if($asPng) {
        $stream = New-Object System.IO.MemoryStream
        $bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
        return ,$stream.ToArray()
    }

    $width = $bitmap.Width
    $height = $bitmap.Height
    $pixels = Get-Pixels $bitmap

    $stream = New-Object System.IO.MemoryStream
    $writer = New-Object System.IO.BinaryWriter($stream)

    # BITMAPINFOHEADER; height covers the XOR image plus the AND mask
    $writer.Write([uint32]40)
    $writer.Write([int32]$width)
    $writer.Write([int32]($height * 2))
    $writer.Write([uint16]1)
    $writer.Write([uint16]32)
    $writer.Write([uint32]0)  # BI_RGB
    $writer.Write([uint32]0)  # size of the image data
    $writer.Write([int32]0)   # pixels per metre, X
    $writer.Write([int32]0)   # pixels per metre, Y
    $writer.Write([uint32]0)  # colours used
    $writer.Write([uint32]0)  # important colours

    # XOR image, bottom-up as DIBs require
    for($y = $height - 1; $y -ge 0; $y--) {
        $writer.Write($pixels.Bytes, $y * $pixels.Stride, $width * 4)
    }

    # AND mask: 1bpp, each row padded to 32 bits, all zero because the alpha
    # channel already carries the transparency
    $maskRow = [int]([math]::Ceiling($width / 32.0) * 4)
    $writer.Write((New-Object byte[] ($maskRow * $height)), 0, $maskRow * $height)
    $writer.Flush()

    return ,$stream.ToArray()
}


# --- icon set ---------------------------------------------------------------

$sourcePath = (Resolve-Path $Source).Path
$sourceBitmap = [System.Drawing.Bitmap]::FromFile($sourcePath)
Write-Output ("source: {0} ({1}x{2})" -f $sourcePath, $sourceBitmap.Width, $sourceBitmap.Height)

$images = @()
foreach($size in $IcoSizes) {
    $bitmap = Resize-Icon $sourceBitmap $size
    $data = ConvertTo-IcoImage $bitmap ($size -ge 128)
    $bitmap.Dispose()
    $images += ,[pscustomobject]@{ Size = $size; Data = $data }
}

$stream = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter($stream)
$writer.Write([uint16]0)                # reserved
$writer.Write([uint16]1)                # type: icon
$writer.Write([uint16]$images.Count)

$offset = 6 + 16 * $images.Count
foreach($image in $images) {
    $dimension = if($image.Size -ge 256) { 0 } else { $image.Size }   # 0 means 256
    $writer.Write([byte]$dimension)
    $writer.Write([byte]$dimension)
    $writer.Write([byte]0)              # palette entries
    $writer.Write([byte]0)              # reserved
    $writer.Write([uint16]1)            # colour planes
    $writer.Write([uint16]32)           # bits per pixel
    $writer.Write([uint32]$image.Data.Length)
    $writer.Write([uint32]$offset)
    $offset += $image.Data.Length
}
foreach($image in $images) {
    $writer.Write($image.Data, 0, $image.Data.Length)
}
$writer.Flush()
[System.IO.File]::WriteAllBytes($IcoPath, $stream.ToArray())
Write-Output ("wrote {0} with sizes {1}" -f $IcoPath, ($IcoSizes -join ', '))

# --- window icon pixels -----------------------------------------------------

$windowBitmap = Resize-Icon $sourceBitmap $WindowIconSize
$pixels = Get-Pixels $windowBitmap
$windowBitmap.Dispose()
$sourceBitmap.Dispose()

$rgba = New-Object byte[] ($WindowIconSize * $WindowIconSize * 4)
for($y = 0; $y -lt $WindowIconSize; $y++) {
    # SDL surfaces are stored top-down, which is the PNG's own order as well
    $sourceRow = $y * $pixels.Stride
    for($x = 0; $x -lt $WindowIconSize; $x++) {
        $from = $sourceRow + $x * 4
        $to = ($y * $WindowIconSize + $x) * 4
        $rgba[$to + 0] = $pixels.Bytes[$from + 2]  # r
        $rgba[$to + 1] = $pixels.Bytes[$from + 1]  # g
        $rgba[$to + 2] = $pixels.Bytes[$from + 0]  # b
        $rgba[$to + 3] = $pixels.Bytes[$from + 3]  # a
    }
}

$byteLines = New-Object System.Collections.Generic.List[string]
$current = New-Object System.Text.StringBuilder
for($i = 0; $i -lt $rgba.Length; $i++) {
    [void]$current.Append(('0x{0:x2}, ' -f $rgba[$i]))
    if(($i + 1) % 16 -eq 0) {
        $byteLines.Add($current.ToString().TrimEnd())
        [void]$current.Clear()
    }
}
if($current.Length -gt 0) { $byteLines.Add($current.ToString().TrimEnd()) }

$header = @"
#ifndef Simple3dModelViewer_WindowIconData_h
#define Simple3dModelViewer_WindowIconData_h
/*
    Generated by tools/make_icon.ps1 from resources/icon-source.png -- do not
    edit; change the artwork and rerun the script instead.
*/

namespace WindowIconData {

/** Edge length of the window icon in pixels */
constexpr int Size = $WindowIconSize;

/** RGBA8 pixels, top-down, as SDL surfaces store them */
extern const unsigned char Pixels[Size*Size*4];

}  // namespace WindowIconData

#endif
"@

$cpp = @"
/* Generated by tools/make_icon.ps1 from resources/icon-source.png -- do not edit */
#include "WindowIconData.h"

namespace WindowIconData {

const unsigned char Pixels[Size*Size*4] = {
$($byteLines -join [Environment]::NewLine)
};

}  // namespace WindowIconData
"@

[System.IO.File]::WriteAllText($HeaderPath, $header)
[System.IO.File]::WriteAllText($CppPath, $cpp)
Write-Output ("wrote {0} and {1} with {2}x{2} RGBA pixels" -f $HeaderPath, $CppPath, $WindowIconSize)
