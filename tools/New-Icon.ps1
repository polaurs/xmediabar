# Produces a multi-resolution, transparent Windows icon from the app's level meter.
param([string]$Path = 'build/app.ico')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$frames = [Collections.Generic.List[object]]::new()
foreach ($size in 16,20,24,32,40,48,64,128,256) {
    $bitmap = [Drawing.Bitmap]::new($size, $size, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($bitmap)
    $g.SmoothingMode = [Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.ScaleTransform($size / 256, $size / 256)
    $background = [Drawing.Drawing2D.LinearGradientBrush]::new(
        [Drawing.Point]::new(0,0), [Drawing.Point]::new(240,240),
        [Drawing.Color]::FromArgb(39,68,82), [Drawing.Color]::FromArgb(11,15,28))
    $accent = [Drawing.Drawing2D.LinearGradientBrush]::new(
        [Drawing.Point]::new(50,30), [Drawing.Point]::new(213,222),
        [Drawing.Color]::FromArgb(109,235,208), [Drawing.Color]::FromArgb(200,231,255))
    $pathShape = [Drawing.Drawing2D.GraphicsPath]::new()
    $pathShape.AddArc(3,3,128,128,180,90)
    $pathShape.AddArc(125,3,128,128,270,90)
    $pathShape.AddArc(125,125,128,128,0,90)
    $pathShape.AddArc(3,125,128,128,90,90)
    $pathShape.CloseFigure()
    $g.FillPath($background, $pathShape)
    $heights = 62,112,171,88,49
    for ($i = 0; $i -lt 5; $i++) {
        $x = 49 + 34 * $i
        $h = $heights[$i]
        $y = 128 - $h / 2
        $g.FillRectangle($accent, $x, $y+11, 22, $h-22)
        $g.FillEllipse($accent, $x, $y, 22, 22)
        $g.FillEllipse($accent, $x, $y+$h-22, 22, 22)
    }
    $g.Dispose()
    $pathShape.Dispose()
    $background.Dispose()
    $accent.Dispose()
    $memory = [IO.MemoryStream]::new()
    $bitmap.Save($memory, [Drawing.Imaging.ImageFormat]::Png)
    $frames.Add([pscustomobject]@{ Size=$size; Bytes=$memory.ToArray() })
    $bitmap.Dispose()
    $memory.Dispose()
}
$file = [IO.BinaryWriter]::new([IO.File]::Create([IO.Path]::GetFullPath($Path, "$pwd")))
try {
    $file.Write([uint16]0)
    $file.Write([uint16]1)
    $file.Write([uint16]$frames.Count)
    $offset = 6 + 16 * $frames.Count
    foreach ($frame in $frames) {
        $file.Write([byte]($frame.Size % 256))
        $file.Write([byte]($frame.Size % 256))
        $file.Write([uint16]0)
        $file.Write([uint16]1)
        $file.Write([uint16]32)
        $file.Write([int]$frame.Bytes.Length)
        $file.Write([int]$offset)
        $offset += $frame.Bytes.Length
    }
    foreach ($frame in $frames) { $file.Write($frame.Bytes) }
} finally { $file.Dispose() }
