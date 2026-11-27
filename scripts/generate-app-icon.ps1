param([ValidateRange(1,4)][double]$LogoScale=2)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$root=Split-Path -Parent $PSScriptRoot
$source=Join-Path $root 'icon.png'
$destination=Join-Path $root 'src/VOFELO/Assets/AppIcon.ico'
$original=[Drawing.Image]::FromFile($source)
# Center the crop on the visible light logo rather than the surrounding dark/transparent padding.
$minX=$original.Width;$minY=$original.Height;$maxX=-1;$maxY=-1
for($y=0;$y -lt $original.Height;$y+=8) {for($x=0;$x -lt $original.Width;$x+=8) {
    $pixel=$original.GetPixel($x,$y)
    if($pixel.A -ge 128 -and [Math]::Max($pixel.R,[Math]::Max($pixel.G,$pixel.B)) -ge 160) {
        $minX=[Math]::Min($minX,$x);$minY=[Math]::Min($minY,$y);$maxX=[Math]::Max($maxX,$x);$maxY=[Math]::Max($maxY,$y)
    }
}}
$centerX=$original.Width/2;$centerY=$original.Height/2
if($maxX -ge 0) {$centerX=($minX+$maxX)/2;$centerY=($minY+$maxY)/2}
$cropWidth=$original.Width/$LogoScale;$cropHeight=$original.Height/$LogoScale
$crop=[Drawing.RectangleF]::new([single]($centerX-$cropWidth/2),[single]($centerY-$cropHeight/2),[single]$cropWidth,[single]$cropHeight)
$entries=[Collections.Generic.List[byte[]]]::new()
$sizes=@(16,24,32,48,64,128,256)
try {
    foreach($size in $sizes) {
        $bitmap=[Drawing.Bitmap]::new($size,$size,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $graphics=[Drawing.Graphics]::FromImage($bitmap)
            try {
                $graphics.Clear([Drawing.Color]::Transparent)
                $graphics.InterpolationMode=[Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
                $graphics.PixelOffsetMode=[Drawing.Drawing2D.PixelOffsetMode]::HighQuality
                $factor=[Math]::Min($size/$original.Width,$size/$original.Height)
                $width=[int][Math]::Round($original.Width*$factor);$height=[int][Math]::Round($original.Height*$factor)
                $graphics.DrawImage($original,[Drawing.RectangleF]::new([single](($size-$width)/2),[single](($size-$height)/2),[single]$width,[single]$height),$crop,[Drawing.GraphicsUnit]::Pixel)
            } finally { $graphics.Dispose() }
            $buffer=[IO.MemoryStream]::new()
            try {
                if($size -eq 256) { $bitmap.Save($buffer,[Drawing.Imaging.ImageFormat]::Png) }
                else {
                    # Native DIB frames ensure tray/Win32 icon consumers render the small sizes correctly.
                    $dib=[IO.BinaryWriter]::new($buffer,[Text.Encoding]::UTF8,$true)
                    $maskStride=[int]([Math]::Ceiling($size/32.0)*4)
                    $dib.Write([uint32]40);$dib.Write([int]$size);$dib.Write([int]($size*2));$dib.Write([uint16]1);$dib.Write([uint16]32)
                    $dib.Write([uint32]0);$dib.Write([uint32]($size*$size*4+$maskStride*$size))
                    for($field=0;$field -lt 4;$field++){$dib.Write([uint32]0)}
                    $bits=$bitmap.LockBits([Drawing.Rectangle]::new(0,0,$size,$size),[Drawing.Imaging.ImageLockMode]::ReadOnly,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
                    try {
                        $row=[byte[]]::new($size*4)
                        for($y=$size-1;$y -ge 0;$y--) { [Runtime.InteropServices.Marshal]::Copy([IntPtr]::Add($bits.Scan0,$y*$bits.Stride),$row,0,$row.Length);$dib.Write($row) }
                    } finally {$bitmap.UnlockBits($bits)}
                    $dib.Write([byte[]]::new($maskStride*$size));$dib.Dispose()
                }
                $entries.Add($buffer.ToArray())
            } finally {$buffer.Dispose()}
        } finally {$bitmap.Dispose()}
    }
} finally {$original.Dispose()}
$stream=[IO.File]::Create($destination);$writer=[IO.BinaryWriter]::new($stream)
try {
    $writer.Write([uint16]0);$writer.Write([uint16]1);$writer.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    for($i=0;$i -lt $sizes.Count;$i++) {
        $encoded=if($sizes[$i] -eq 256){0}else{$sizes[$i]}
        $writer.Write([byte]$encoded);$writer.Write([byte]$encoded);$writer.Write([byte]0);$writer.Write([byte]0)
        $writer.Write([uint16]1);$writer.Write([uint16]32);$writer.Write([uint32]$entries[$i].Length);$writer.Write([uint32]$offset);$offset+=$entries[$i].Length
    }
    foreach($bytes in $entries){$writer.Write($bytes)}
} finally {$writer.Dispose()}
