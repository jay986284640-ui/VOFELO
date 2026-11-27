# Rebuild native WPF geometry resources from the vendored Microsoft SVG subset.
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$lines=[Collections.Generic.List[string]]::new()
$lines.Add('<ResourceDictionary xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">')
foreach($file in Get-ChildItem (Join-Path $root 'src/VOFELO/Assets/Fluent') -Filter '*.svg' | Sort-Object Name) {
    [xml]$svg=Get-Content $file.FullName -Raw
    $paths=$svg.SelectNodes('//*[local-name()="path"]')
    if(!$paths.Count -or $svg.SelectNodes('//*[not(local-name()="svg" or local-name()="path")]').Count) { throw "Unsupported SVG elements: $file" }
    $lines.Add('<GeometryGroup x:Key="Fluent.'+$file.BaseName+'" FillRule="Nonzero">')
    foreach($path in $paths) {
        if($path.transform -or $path.stroke) { throw "Unsupported SVG: $file" }
        $rule=if($path.'fill-rule' -eq 'evenodd') {'F0 '} else {'F1 '}
        $data=[Security.SecurityElement]::Escape($rule+$path.d)
        $lines.Add('<PathGeometry Figures="'+[Security.SecurityElement]::Escape($path.d)+'" FillRule="'+$(if($path.'fill-rule' -eq 'evenodd'){'EvenOdd'}else{'Nonzero'})+'"/>')
    }
    $lines.Add('</GeometryGroup>')
}
$lines.Add('</ResourceDictionary>')
[IO.File]::WriteAllLines((Join-Path $root 'src/VOFELO/Assets/FluentIcons.xaml'),$lines,[Text.UTF8Encoding]::new($false))
