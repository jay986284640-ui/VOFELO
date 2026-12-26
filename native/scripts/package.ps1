# Builds both portable previews. Never reads an existing installation or plugin cache.
param([switch]$Offline, [string]$PluginDirectory)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$PluginDirectory) { $PluginDirectory = Join-Path $root 'out/plugins' }
$lock = Get-Content -Raw -Encoding UTF8 -LiteralPath "$root/packaging/plugins.json" | ConvertFrom-Json
$catalog = Get-Content -Raw -Encoding UTF8 -LiteralPath "$root/packaging/services.defaults.json" | ConvertFrom-Json
if ($lock.schemaVersion -ne 1 -or $lock.plugins.Count -ne $catalog.instances.Count) { throw 'Invalid plugin lock' }
if ($Offline) {
    foreach ($source in @('quickjs-0.11.0.zip','miniz-3.0.2.zip')) {
        if (!(Test-Path -LiteralPath "$root/out/$source")) { throw "Missing offline source: $source" }
    }
}
# Only the five reviewed archives enter the installer, even if other plugins are nearby.
$packages = New-Item -ItemType Directory -Path "$root/out/packages-$([guid]::NewGuid())"
foreach ($item in $catalog.instances) {
    $pinned = @($lock.plugins | Where-Object { $_.id -ceq $item.id -and $_.version -ceq $item.version })
    if ($pinned.Count -ne 1 -or $pinned[0].sha256 -notmatch '^[0-9a-f]{64}$') { throw "Missing lock for $($item.id)" }
    $name = "$($item.id)-$($item.version).vofplugin"
    $source = Join-Path $PluginDirectory $name
    if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing $name from $($pinned[0].repository)" }
    Copy-Item -LiteralPath $source -Destination $packages.FullName
    if ((Get-FileHash -LiteralPath (Join-Path $packages.FullName $name)).Hash -ne $pinned[0].sha256) {
        throw "Unapproved plugin archive: $name"
    }
}
& "$PSScriptRoot/preview.ps1"
$bin = Join-Path $root 'out/build/win-x64/Release'
$out = Join-Path $root 'out'
$stage = New-Item -ItemType Directory -Path (Join-Path $out ("standard-" + [guid]::NewGuid()))
$bundle = $stage.FullName
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory("$out/VOFELO-native-preview-win-x64.zip",$bundle)
$defaults = Get-Content -Raw -Encoding UTF8 -LiteralPath "$bundle/settings.defaults.json" | ConvertFrom-Json
foreach ($action in $defaults.ShortcutEnabled.PSObject.Properties) { $action.Value = $true }
$defaults | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 -LiteralPath "$bundle/settings.defaults.json"
Copy-Item -LiteralPath "$root/packaging/services.defaults.json" -Destination $bundle
Push-Location $out
try {
    & "$bin/services_check.exe" --packages $packages.FullName $bundle
    if ($LASTEXITCODE) { throw 'Standalone plugin installation or execution failed.' }
    Write-Output 'PASS locked packages, mock HTTP, image transfer and real local OCR'
    & "$bin/services_check.exe" $bundle
    if ($LASTEXITCODE) { throw 'Standard offline OCR fixture failed.' }
    Write-Output 'PASS Standard offline OCR fixture'
} finally { Pop-Location }
$destination = Join-Path $out 'VOFELO-native-standard-preview-win-x64.zip'
$pending = Join-Path $out ("standard-" + [guid]::NewGuid() + '.zip')
# Always use slash-separated paths and stable timestamps, including on .NET Framework.
function Write-DistributionArchive([string]$Directory,[string]$Path) {
    $archive = [IO.Compression.ZipFile]::Open($Path,[IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($file in Get-ChildItem -LiteralPath $Directory -File -Recurse | Sort-Object FullName) {
            $name = $file.FullName.Substring($Directory.Length + 1).Replace('\','/')
            $entry = $archive.CreateEntry($name)
            $entry.LastWriteTime = [DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
            $inputFile = $file.OpenRead()
            try {
                $stream = $entry.Open()
                try { $inputFile.CopyTo($stream) } finally { $stream.Dispose() }
            } finally { $inputFile.Dispose() }
        }
    } finally { $archive.Dispose() }
}
Write-DistributionArchive $bundle $pending
& "$PSScriptRoot/check-package.ps1" -Archive $pending -Edition Standard -VerifyBuild -PluginDirectory $packages.FullName
Move-Item -LiteralPath $pending -Destination $destination -Force
Get-Item -LiteralPath $destination | Select-Object FullName, Length
