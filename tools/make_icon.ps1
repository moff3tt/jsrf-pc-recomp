# Generates launcher.ico (original art in the launcher palette) and rebuilds JSRF Launcher.exe with it.
# Usage: powershell -NoProfile -File tools\make_icon.ps1
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent $PSScriptRoot
$sizes = 16, 32, 48, 64, 128, 256

function New-Frame([int]$s) {
    $bmp = New-Object Drawing.Bitmap($s, $s, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'; $g.TextRenderingHint = 'AntiAliasGridFit'
    $r = [int]($s * 0.22)
    $path = New-Object Drawing.Drawing2D.GraphicsPath
    $d = $r * 2
    $path.AddArc(0, 0, $d, $d, 180, 90); $path.AddArc($s - $d - 1, 0, $d, $d, 270, 90)
    $path.AddArc($s - $d - 1, $s - $d - 1, $d, $d, 0, 90); $path.AddArc(0, $s - $d - 1, $d, $d, 90, 90)
    $path.CloseFigure()
    $g.FillPath((New-Object Drawing.SolidBrush([Drawing.Color]::FromArgb(18, 18, 24))), $path)
    $pen = New-Object Drawing.Pen([Drawing.Color]::FromArgb(255, 64, 160), [single][Math]::Max(1, $s * 0.05))
    $g.DrawPath($pen, $path)
    # Lime "J" (hook shape), slanted like a tag
    $lime = New-Object Drawing.Pen([Drawing.Color]::FromArgb(166, 226, 46), [single]($s * 0.15))
    $lime.StartCap = 'Round'; $lime.EndCap = 'Round'; $lime.LineJoin = 'Round'
    $pts = [Drawing.PointF[]]@(
        [Drawing.PointF]::new([single]($s * 0.62), [single]($s * 0.20)),
        [Drawing.PointF]::new([single]($s * 0.58), [single]($s * 0.60)),
        [Drawing.PointF]::new([single]($s * 0.50), [single]($s * 0.76)),
        [Drawing.PointF]::new([single]($s * 0.34), [single]($s * 0.76)),
        [Drawing.PointF]::new([single]($s * 0.28), [single]($s * 0.64)))
    $g.DrawCurve($lime, $pts, [single]0.4)
    # Pink spray dots
    $pb = New-Object Drawing.SolidBrush([Drawing.Color]::FromArgb(255, 64, 160))
    $g.FillEllipse($pb, [single]($s * 0.72), [single]($s * 0.58), [single]($s * 0.12), [single]($s * 0.12))
    $g.FillEllipse($pb, [single]($s * 0.78), [single]($s * 0.74), [single]($s * 0.07), [single]($s * 0.07))
    $g.Dispose()
    return $bmp
}

$ms = New-Object IO.MemoryStream
$bw = New-Object IO.BinaryWriter($ms)
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
$pngs = @()
foreach ($s in $sizes) {
    $b = New-Frame $s; $m = New-Object IO.MemoryStream
    $b.Save($m, [Drawing.Imaging.ImageFormat]::Png); $pngs += , $m.ToArray(); $b.Dispose()
}
$off = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $wb = if ($s -ge 256) { 0 } else { $s }
    $bw.Write([byte]$wb); $bw.Write([byte]$wb); $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32); $bw.Write([uint32]$pngs[$i].Length); $bw.Write([uint32]$off)
    $off += $pngs[$i].Length
}
foreach ($p in $pngs) { $bw.Write($p) }
$bw.Flush()
$ico = Join-Path $root 'launcher.ico'
[IO.File]::WriteAllBytes($ico, $ms.ToArray())
Write-Host "wrote $ico"

$csc = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe'
Push-Location $root
& $csc /nologo /target:winexe /win32icon:launcher.ico /reference:System.Windows.Forms.dll /out:"JSRF Launcher.exe" launcher_stub.cs
Pop-Location
Write-Host "built JSRF Launcher.exe"
