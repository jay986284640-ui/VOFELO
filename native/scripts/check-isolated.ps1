# Rebuild in a fresh source tree without inheriting generated projects, legacy binaries or installed plugins.
param([switch]$Offline, [switch]$Standard)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$tree = New-Item -ItemType Directory -Path (Join-Path $root ("out/isolated-" + [guid]::NewGuid()))
foreach ($item in @('assets','packaging','scripts','src','tests','CMakeLists.txt','CMakePresets.json')) {
    Copy-Item -LiteralPath (Join-Path $root $item) -Destination $tree.FullName -Recurse
}
$docs = New-Item -ItemType Directory -Path (Join-Path $tree.FullName 'docs')
Copy-Item -LiteralPath "$root/docs/plugin-development.md" -Destination $docs.FullName
if ($Offline) {
    $cache = New-Item -ItemType Directory -Path (Join-Path $tree.FullName 'out')
    $archives = @('quickjs-0.11.0.zip','miniz-3.0.2.zip')
    foreach ($item in $archives) {
        Copy-Item -LiteralPath (Join-Path $root "out/$item") -Destination $cache.FullName
    }
}
if ($Standard) {
    $packages = New-Item -ItemType Directory -Path "$tree/out/plugins" -Force
    $lock = Get-Content -Raw -Encoding UTF8 -LiteralPath "$root/packaging/plugins.json" | ConvertFrom-Json
    foreach ($plugin in $lock.plugins) {
        Copy-Item -LiteralPath "$root/out/plugins/$($plugin.id)-$($plugin.version).vofplugin" -Destination $packages.FullName
    }
}
Push-Location $tree.FullName
try {
    if ($Standard) {
        & "$tree/scripts/package.ps1" -Offline:$Offline
    } else {
        & "$tree/scripts/preview.ps1"
    }
    & "$tree/scripts/check.ps1" -Configuration Debug
} finally { Pop-Location }
