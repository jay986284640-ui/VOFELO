# Convert the vendored 24-unit Fluent paths to compact, device-independent contours.
# Only the Windows build host needs PresentationCore. No XAML or CLR in the shipped application.
param([Parameter(Mandatory)][string]$OutputFile)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationCore
$source = Join-Path $PSScriptRoot '../assets/fluent'
$lines = [Collections.Generic.List[string]]::new()
$lines.Add('// Generated from Microsoft Fluent UI System Icons. See assets/fluent/LICENSE.txt.')
foreach ($file in Get-ChildItem -LiteralPath $source -Filter '*.svg' | Sort-Object Name) {
    [xml]$svg = Get-Content -Raw -LiteralPath $file.FullName
    if ($svg.svg.viewBox -ne '0 0 24 24' -or $svg.SelectNodes('//*[not(local-name()="svg" or local-name()="path")]').Count) {
        throw "Unsupported viewport or elements in $file"
    }
    $bytes = [Collections.Generic.List[byte]]::new()
    foreach ($path in $svg.SelectNodes('//*[local-name()="path"]')) {
        if ($path.transform -or $path.stroke) { throw "Unsupported transform or stroke in $file" }
        $rule = if ($path.'fill-rule' -eq 'evenodd') { 'F0 ' } else { 'F1 ' }
        $geometry = [Windows.Media.Geometry]::Parse($rule + $path.d)
        $tolerance = [Windows.Media.ToleranceType]::Absolute
        $outline = $geometry.GetOutlinedPathGeometry(0.025, $tolerance).GetFlattenedPathGeometry(0.025, $tolerance)
        foreach ($figure in $outline.Figures) {
            $points = @($figure.StartPoint)
            foreach ($line in $figure.Segments) {
                if ($line -is [Windows.Media.PolyLineSegment]) { $points += $line.Points }
                elseif ($line -is [Windows.Media.LineSegment]) { $points += $line.Point }
                else { throw "Unflattened curve in $file" }
            }
            if ($points.Count -gt 512) { throw "Contour too long in $file" }
            foreach ($point in $points) {
                foreach ($coordinate in @($point.X, $point.Y)) {
                    $value = [Math]::Round($coordinate * 10)
                    if ($value -lt 0 -or $value -gt 240) { throw "Coordinate outside viewBox in $file" }
                    $bytes.Add([byte]$value)
                }
            }
            $bytes.Add(255)
        }
    }
    if (!$bytes.Count) { throw "Missing icon geometry in $file" }
    $name = ($file.BaseName.Split('_') | ForEach-Object { $_.Substring(0,1).ToUpperInvariant() + $_.Substring(1) }) -join ''
    $lines.Add("case Icon::$($name): { static constexpr BYTE shape[] = {" + ($bytes -join ',') + "}; return shape; }")
}
[IO.File]::WriteAllLines($OutputFile, $lines, [Text.UTF8Encoding]::new($false))
