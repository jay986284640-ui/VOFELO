# Interactive only. -HistoryOnly disables all registrations and uses window messages for selection and copy.
# The fixture uses real shortcuts, moves the pointer and temporarily replaces the clipboard unless -ShortcutsOnly is set.
param([ValidateSet('Debug','Release')][string]$Configuration='Release',[switch]$ShortcutsOnly,[switch]$HistoryOnly,
      [ValidateSet('Lite','Standard')][string]$Edition,[switch]$SecondaryScreen,[switch]$AlternateKeys)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$bin="$root/out/build/win-x64/$Configuration"
if (!(Test-Path -LiteralPath "$bin/input_check.exe")) { throw 'Build the selected configuration first' }
if (($HistoryOnly -and $ShortcutsOnly) -or ($Edition -and ($HistoryOnly -or $ShortcutsOnly))) { throw 'Choose one input test mode' }
if ($SecondaryScreen -and $Edition -ne 'Standard') { throw 'Secondary screen test requires -Edition Standard' }
if ($AlternateKeys -and !$ShortcutsOnly) { throw 'Alternate keys require -ShortcutsOnly' }
if (!$HistoryOnly -and !$AlternateKeys -and (Get-Process -Name VOFELO -ErrorAction SilentlyContinue)) { throw 'Exit VOFELO before this test' }
$work=New-Item -ItemType Directory -Path "$root/out/real-input-$([guid]::NewGuid())"
$bundle=$work.FullName
if ($Edition) {
    $prefix=if ($Edition -eq 'Standard') { 'standard-' } else { '' }
    $archive="$root/out/VOFELO-native-$($prefix)preview-win-x64.zip"
    & "$PSScriptRoot/check-package.ps1" -Archive $archive -Edition $Edition
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $bundle=Join-Path $work.FullName 'bundle'
    [IO.Compression.ZipFile]::ExtractToDirectory($archive,$bundle)
    if ((Get-FileHash -LiteralPath "$bundle/VOFELO.exe").Hash -ne (Get-FileHash -LiteralPath "$bin/VOFELO.exe").Hash) {
        throw 'Package and selected build differ'
    }
} else {
    Copy-Item -LiteralPath "$bin/VOFELO.exe","$bin/vofelo-js.exe" -Destination $work.FullName
    $settings=Get-Content -Raw -Encoding UTF8 -LiteralPath "$root/assets/settings.defaults.json" | ConvertFrom-Json
    foreach ($flag in $settings.ShortcutEnabled.PSObject.Properties) { $flag.Value=!$HistoryOnly }
    if ($AlternateKeys) {
        $settings.CaptureHotkey='Ctrl+F21'
        $settings.TranslateHotkey='Ctrl+F22'
        $settings.OcrHotkey='Ctrl+F23'
        $delay = ($settings.ExtraHotkeys.PSObject.Properties | Select-Object -First 1).Name
        $settings.ExtraHotkeys.$delay='Ctrl+F24'
    }
    $settings | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath "$work/settings.defaults.json" -Encoding UTF8
}
if (!$ShortcutsOnly -and !$HistoryOnly -and $Edition -ne 'Lite') {
    $profileRoot="$work/VOFELO-Test/native-v1"
    $fixture=New-Item -ItemType Directory -Path "$profileRoot/plugins/org.test.input/1.0.0" -Force
    '{"schemaVersion":1,"apiVersion":1,"id":"org.test.input","version":"1.0.0","name":"Local","kind":"translate","runtime":"js","entry":"main.js"}' | Set-Content -LiteralPath "$fixture/plugin.json" -Encoding ASCII
    'export function translate(ctx,input){return {text:input.text+"!"}}' | Set-Content -LiteralPath "$fixture/main.js" -Encoding ASCII
    $services='{"schemaVersion":1,"instances":[{"id":"org.test.input","version":"1.0.0","key":"test","name":"Local","config":"{}","enabled":true}]}' | ConvertFrom-Json
    if ($Edition -eq 'Standard') {
        $defaults=Get-Content -Raw -Encoding UTF8 -LiteralPath "$bundle/services.defaults.json" | ConvertFrom-Json
        $local=@($defaults.instances | Where-Object { $_.id -eq 'org.vofelo.paddle' -and $_.bundled -and $_.enabled })
        if ($local.Count -ne 1) { throw 'Missing local OCR' }
        $services.instances += $local
    }
    $services | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath "$profileRoot/services.json" -Encoding UTF8
}
$start=[Diagnostics.ProcessStartInfo]::new("$bundle/VOFELO.exe",'--isolated --settings')
$start.UseShellExecute=$false
$start.EnvironmentVariables['LOCALAPPDATA']=$work.FullName
$app=[Diagnostics.Process]::Start($start)
try {
    $mode = if ($Edition) { '--'+$Edition.ToLowerInvariant() } elseif ($ShortcutsOnly) { '--shortcuts-only' } elseif ($HistoryOnly) { '--history-only' } else { '--interactive' }
    if ($SecondaryScreen) { $mode = '--standard-secondary' }
    if ($AlternateKeys) { $mode = '--alternate-keys' }
    & "$bin/input_check.exe" $mode $app.Id
    if ($LASTEXITCODE) { throw "Interactive input test failed ($LASTEXITCODE)" }
} finally {
    if (!$app.WaitForExit(4000)) {
        $app.Kill()
        throw 'Isolated test instance did not exit'
    }
    $app.Dispose()
}
# Successful package checks otherwise leave a full copy of the OCR runtime behind.
if ($Edition) {
    $out=(Resolve-Path -LiteralPath "$root/out").Path
    $dir=Get-Item -LiteralPath $work.FullName
    if ($dir.Parent.FullName -ne $out -or $dir.Name -notmatch '^real-input-[a-f0-9-]{36}$' -or
        ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unexpected test directory' }
    Remove-Item -LiteralPath $dir.FullName -Recurse -Force
}
