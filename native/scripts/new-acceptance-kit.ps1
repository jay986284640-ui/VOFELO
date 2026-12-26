# Build the portable verification kit only from checked Release packages.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'out'
$bin = Join-Path $out 'build/win-x64/Release'
$files = [ordered]@{}
foreach ($edition in 'Lite','Standard') {
    $prefix = if ($edition -eq 'Standard') { 'standard-' } else { '' }
    $name = "VOFELO-native-$($prefix)preview-win-x64.zip"
    $path = Join-Path $out $name
    $parameters = @{ Archive=$path; Edition=$edition; VerifyBuild=$true }
    if ($edition -eq 'Standard') { $parameters.PluginDirectory = Join-Path $out 'plugins' }
    & "$PSScriptRoot/check-package.ps1" @parameters
    $files["out/$name"] = $path
}
foreach ($name in 'check-desktop.ps1','check-editions.ps1','check-monitors.ps1','desktop-controls.ps1','check-package.ps1') {
    $files["scripts/$name"] = Join-Path $PSScriptRoot $name
}
foreach ($name in 'services_check.exe','toolbar_check.exe','appearance_check.exe','monitors_check.exe') {
    $files["tools/$name"] = Join-Path $bin $name
}
$files['run.ps1'] = Join-Path $PSScriptRoot 'run-acceptance-kit.ps1'
$pending = Join-Path $out ("kit-" + [guid]::NewGuid() + '.zip')
$target = Join-Path $out 'VOFELO-offline-check-win-x64.zip'
$zip = [IO.Compression.ZipFile]::Open($pending,[IO.Compression.ZipArchiveMode]::Create)
try {
    $hashes = [ordered]@{}
    foreach ($item in $files.GetEnumerator()) {
        $level = if ($item.Key.EndsWith('.zip')) { [IO.Compression.CompressionLevel]::NoCompression } else { [IO.Compression.CompressionLevel]::Optimal }
        $null = [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$item.Value,$item.Key,$level)
        $hashes[$item.Key] = (Get-FileHash -LiteralPath $item.Value).Hash
    }
    $writer = [IO.StreamWriter]::new($zip.CreateEntry('files.json').Open())
    try { $writer.WriteLine(($hashes | ConvertTo-Json)) } finally { $writer.Dispose() }
} finally { $zip.Dispose() }
Move-Item -LiteralPath $pending -Destination $target -Force
Get-FileHash -LiteralPath $target
