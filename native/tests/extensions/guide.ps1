param([Parameter(Mandatory)][string]$Driver, [Parameter(Mandatory)][string]$Guide)
$ErrorActionPreference = 'Stop'
$doc = Get-Content -Raw -Encoding UTF8 -LiteralPath $Guide
$root = New-Item -ItemType Directory -Path (Join-Path (Get-Location) ("guide-" + [guid]::NewGuid()))
try {
    $example = New-Item -ItemType Directory -Path (Join-Path $root.FullName 'example')
    foreach ($name in @('plugin.json', 'request.json')) {
        # Only read the JSON immediately following the named heading. Never execute guide snippets.
        $pattern = '(?ms)^### [^\r\n]*example/' + [regex]::Escape($name) + '\s*$(?:(?!^### |^```).)*^```json\r?\n(.*?)^```'
        $blocks = [regex]::Matches($doc, $pattern)
        if ($blocks.Count -ne 1) { throw "Expected exactly one guide example for $name" }
        [IO.File]::WriteAllText((Join-Path $example.FullName $name), $blocks[0].Groups[1].Value, [Text.UTF8Encoding]::new($false))
    }
    $base = Join-Path $root.FullName 'org.example.translate-1.0.0'
    Compress-Archive -LiteralPath "$($example.FullName)/plugin.json", "$($example.FullName)/request.json" -DestinationPath "$base.zip"
    Rename-Item -LiteralPath "$base.zip" -NewName 'org.example.translate-1.0.0.vofplugin'
    & $Driver --guide "$base.vofplugin"
    if ($LASTEXITCODE) { throw "Guide import or translation failed ($LASTEXITCODE)" }
} finally {
    Remove-Item -LiteralPath $root.FullName -Force -Recurse
}
