param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$src=[Drawing.Image]::FromFile("$PSScriptRoot\firmware\smartway.png")
$frame=[Drawing.Bitmap]::new(480,480)
$g=[Drawing.Graphics]::FromImage($frame)
$g.InterpolationMode=[Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
$g.DrawImage($src,0,0,480,480)
$g.Dispose()
$src.Dispose()
$lines=[Collections.Generic.List[string]]::new()
$lines.Add('static const uint16_t smartway_pixels[480*480] = {')
for($y=0;$y -lt 480;$y++){
    $line=[Text.StringBuilder]::new()
    for($x=0;$x -lt 480;$x++){
        $p=$frame.GetPixel($x,$y).ToArgb()
        $v=(($p -shr 8) -band 0xf800) -bor (($p -shr 5) -band 0x7e0) -bor (($p -shr 3) -band 31)
        [void]$line.Append($v).Append(',')
    }
    $lines.Add($line.ToString())
}
$frame.Dispose()
$lines.Add('};')
[IO.File]::WriteAllLines($Destination,$lines)
