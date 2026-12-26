# Standard requires the exact five separately published archives. Never build plugin source here.
param([string]$PluginRelease)
$ErrorActionPreference = 'Stop'
if (!$PluginRelease) {
    & "$PSScriptRoot/preview.ps1"
    return
}
if ($PluginRelease -notmatch '^[\w-]+/[\w.-]+/[\w.-]+$') {
    throw 'Use owner/repository/tag for VOFELO_PLUGIN_RELEASE'
}
$owner,$repo,$tag = $PluginRelease.Split('/')
$root = Split-Path -Parent $PSScriptRoot
$lock = Get-Content -Raw -Encoding UTF8 -LiteralPath "$root/packaging/plugins.json" | ConvertFrom-Json
$folder = New-Item -ItemType Directory -Path "$root/out/ci-plugins-$([guid]::NewGuid())"
foreach ($plugin in $lock.plugins) {
    if ($plugin.id -notmatch '^[a-z0-9.-]+$' -or $plugin.version -notmatch '^\d+\.\d+\.\d+$') {
        throw 'Invalid package name in plugin lock'
    }
    $name = "$($plugin.id)-$($plugin.version).vofplugin"
    $file = Join-Path $folder.FullName $name
    $url = "https://github.com/$owner/$repo/releases/download/$tag/$name"
    & curl.exe --fail --silent --show-error --location --retry 2 --max-time 180 --output $file $url
    if ($LASTEXITCODE -or (Get-FileHash -LiteralPath $file).Hash -ne $plugin.sha256) {
        throw "Missing or unapproved plugin package: $name"
    }
}
& "$PSScriptRoot/package.ps1" -PluginDirectory $folder.FullName
