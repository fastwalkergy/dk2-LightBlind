# Generates the small overheat warning marker shown above an overheated trooper in mod/textures/hud.
param([string]$PreviewDir)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$scale = 4
$size = 64
$outDir = Join-Path $PSScriptRoot '..\mod\textures\hud'

function Px($v) { [single]($v * $scale) }

$canvas = New-Object Drawing.Bitmap (Px $size), (Px $size), ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [Drawing.Graphics]::FromImage($canvas)
$g.SmoothingMode = 'AntiAlias'
$g.Clear([Drawing.Color]::FromArgb(0, 0, 0, 0))

$half = 27
$corner = 5
$side = $half * [Math]::Sqrt(2)
$diamond = New-Object Drawing.Drawing2D.GraphicsPath
$x = Px (-$side / 2); $r = Px $corner; $w = Px $side
$diamond.AddArc($x, $x, 2 * $r, 2 * $r, 180, 90)
$diamond.AddArc($x + $w - 2 * $r, $x, 2 * $r, 2 * $r, 270, 90)
$diamond.AddArc($x + $w - 2 * $r, $x + $w - 2 * $r, 2 * $r, 2 * $r, 0, 90)
$diamond.AddArc($x, $x + $w - 2 * $r, 2 * $r, 2 * $r, 90, 90)
$diamond.CloseFigure()
$turn = New-Object Drawing.Drawing2D.Matrix
$turn.Translate((Px 32), (Px 32))
$turn.Rotate(45)
$diamond.Transform($turn)

$fill = New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 248, 145, 0))
$rim = New-Object Drawing.Pen ([Drawing.Color]::FromArgb(255, 120, 45, 0)), (Px 3)
$g.FillPath($fill, $diamond)
$g.DrawPath($rim, $diamond)

$ink = [Drawing.Color]::FromArgb(255, 255, 248, 230)
$pen = New-Object Drawing.Pen $ink, (Px 7)
$pen.StartCap = 'Round'; $pen.EndCap = 'Round'
$g.DrawLine($pen, (Px 32), (Px 16), (Px 32), (Px 37))
$brush = New-Object Drawing.SolidBrush $ink
$g.FillEllipse($brush, (Px 27.5), (Px 43), (Px 9), (Px 9))

$small = New-Object Drawing.Bitmap $size, $size, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
$gs = [Drawing.Graphics]::FromImage($small)
$gs.CompositingMode = 'SourceCopy'
$gs.InterpolationMode = 'HighQualityBicubic'
$gs.PixelOffsetMode = 'HighQuality'
$gs.DrawImage($canvas, 0, 0, $size, $size)
$gs.Dispose(); $g.Dispose(); $canvas.Dispose()

function Save-Dds($bitmap, $path) {
    $w = $bitmap.Width; $h = $bitmap.Height
    $ms = New-Object IO.MemoryStream
    $bw = New-Object IO.BinaryWriter $ms
    $bw.Write([Text.Encoding]::ASCII.GetBytes('DDS '))
    $bw.Write([uint32]124)
    $bw.Write([uint32]0x100F)
    $bw.Write([uint32]$h); $bw.Write([uint32]$w)
    $bw.Write([uint32]($w * 4))
    $bw.Write([uint32]0); $bw.Write([uint32]0)
    for ($i = 0; $i -lt 11; $i++) { $bw.Write([uint32]0) }
    $bw.Write([uint32]32); $bw.Write([uint32]0x41)
    $bw.Write([uint32]0); $bw.Write([uint32]32)
    $bw.Write([uint32]0x00FF0000); $bw.Write([uint32]0x0000FF00); $bw.Write([uint32]0x000000FF)
    $bw.Write([uint32]4278190080)
    $bw.Write([uint32]0x1000)
    for ($i = 0; $i -lt 4; $i++) { $bw.Write([uint32]0) }
    for ($y = $h - 1; $y -ge 0; $y--) {
        for ($x = 0; $x -lt $w; $x++) {
            $c = $bitmap.GetPixel($x, $y)
            $bw.Write([byte]$c.B); $bw.Write([byte]$c.G); $bw.Write([byte]$c.R); $bw.Write([byte]$c.A)
        }
    }
    $bw.Flush()
    [IO.File]::WriteAllBytes($path, $ms.ToArray())
}

New-Item -ItemType Directory -Force $outDir | Out-Null
$target = Join-Path $outDir 'dk2ml_vlasers_overheat.dds'
Save-Dds $small $target
Write-Host "Wrote $target"

if ($PreviewDir) {
    $preview = New-Object Drawing.Bitmap 128, 128
    $pg = [Drawing.Graphics]::FromImage($preview)
    $pg.Clear([Drawing.Color]::FromArgb(0x5a, 0x5a, 0x5a))
    $pg.DrawImage($small, 32, 32, 64, 64)
    $preview.Save((Join-Path $PreviewDir 'overheat_icon_preview.png'))
    $pg.Dispose(); $preview.Dispose()
}
$small.Dispose()
