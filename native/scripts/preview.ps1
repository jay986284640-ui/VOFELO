# Run from a clean Release build. Only the application and its runtime assets belong in the ZIP.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
& "$PSScriptRoot/check.ps1" -Configuration Release
$bin = Join-Path $root 'out/build/win-x64/Release'
$files = @("$bin/VOFELO.exe", "$bin/vofelo-js.exe", "$root/assets/settings.defaults.json", "$root/assets/NOTICE.txt")
$destination = Join-Path $root 'out/VOFELO-native-preview-win-x64.zip'
$pending = Join-Path $root ('out/lite-' + [guid]::NewGuid() + '.zip')
Compress-Archive -LiteralPath $files -DestinationPath $pending
& "$PSScriptRoot/check-package.ps1" -Archive $pending -Edition Lite -VerifyBuild
Move-Item -LiteralPath $pending -Destination $destination -Force
Get-Item -LiteralPath $destination | Select-Object FullName, Length
