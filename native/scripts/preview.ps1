# Run from a clean Release build. Only the application and its runtime assets belong in the ZIP.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
& "$PSScriptRoot/check.ps1" -Configuration Release
$bin = Join-Path $root 'out/build/win-x64/Release'
$files = @("$bin/VOFELO.exe", "$root/assets/settings.defaults.json", "$root/assets/NOTICE.txt")
$destination = Join-Path $root 'out/VOFELO-native-preview-win-x64.zip'
Compress-Archive -LiteralPath $files -DestinationPath $destination -Force
$package = Get-Item -LiteralPath $destination
if ($package.Length -ge 10000000) { throw 'Preview exceeds the Lite size budget.' }
$package | Select-Object FullName, Length
