# Launch both unmodified packages against the same isolated, synthetic legacy profile.
param([string]$PreviousStandard, [switch]$CheckDefaults)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/desktop-controls.ps1"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = Split-Path -Parent $PSScriptRoot
$work = New-Item -ItemType Directory -Path "$root/out/editions-$([guid]::NewGuid())"
$profileRoot = New-Item -ItemType Directory -Path "$work/VOFELO-Test"
$hostClass = 'VOFELO.Native.Host'
if ([NativeCheck]::FindWindow($hostClass,'VOFELO Native Test') -ne [IntPtr]::Zero) {
    throw 'Isolated session in use'
}

foreach ($edition in 'Lite','Standard') {
    $prefix = if ($edition -eq 'Standard') { 'standard-' } else { '' }
    $archive = "$root/out/VOFELO-native-$($prefix)preview-win-x64.zip"
    & "$PSScriptRoot/check-package.ps1" -Archive $archive -Edition $edition
    [IO.Compression.ZipFile]::ExtractToDirectory($archive,"$work/$edition")
}
if ($CheckDefaults) {
    # Probe only the four known bindings on this thread, releasing every successful probe immediately.
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class BindingProbe {
    [DllImport("user32.dll", SetLastError=true)] static extern bool RegisterHotKey(IntPtr hwnd,int id,uint modifiers,uint key);
    [DllImport("user32.dll", SetLastError=true)] static extern bool UnregisterHotKey(IntPtr hwnd,int id);
    public static bool Occupied(int digit) {
        int id=0x5200+digit;
        if(!RegisterHotKey(IntPtr.Zero,id,2,(uint)(48+digit))) {
            int error=Marshal.GetLastWin32Error();
            if(error==1409) return true;
            throw new Win32Exception(error);
        }
        if(!UnregisterHotKey(IntPtr.Zero,id)) throw new Win32Exception(Marshal.GetLastWin32Error());
        return false;
    }
}
'@
    foreach ($edition in 'Lite','Standard') {
        foreach ($digit in 1..4) {
            if ([BindingProbe]::Occupied($digit)) { throw "Ctrl+$digit already occupied before $edition" }
        }
        $clean = New-Item -ItemType Directory -Path "$work/default-$edition"
        $start = [Diagnostics.ProcessStartInfo]::new("$work/$edition/VOFELO.exe",'--isolated --settings')
        $start.UseShellExecute = $false
        $start.EnvironmentVariables['LOCALAPPDATA'] = $clean.FullName
        $app = [Diagnostics.Process]::Start($start)
        $window = [IntPtr]::Zero
        $ownerId = 0
        try {
            Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,320) -ne [IntPtr]::Zero } "$edition first start"
            $window = [NativeCheck]::FindWindow($hostClass,'VOFELO Native Test')
            $null = [NativeCheck]::GetWindowThreadProcessId($window,[ref]$ownerId)
            if ($ownerId -ne $app.Id) { throw 'Wrong default host' }
            $dialog = [NativeCheck]::WithControl($app.Id,320)
            foreach ($digit in 1..4) {
                $enabled = $edition -eq 'Standard' -or $digit -in 1,4
                if ([BindingProbe]::Occupied($digit) -ne $enabled -or
                    [NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($dialog,319+$digit)) -ne $enabled -or
                    [NativeCheck]::IsWindowVisible([NativeCheck]::GetDlgItem($dialog,329+$digit))) {
                    throw "Unexpected $edition Ctrl+$digit registration or warning"
                }
            }
        } finally {
            if (!$app.HasExited -and $ownerId -eq $app.Id) { [NativeCheck]::Post($window,16,0) }
            if (!$app.WaitForExit(5000)) { $app.Kill(); throw 'Isolated default instance failed to exit' }
            $app.Dispose()
        }
        foreach ($digit in 1..4) {
            if ([BindingProbe]::Occupied($digit)) { throw "Ctrl+$digit occupied after $edition exit" }
        }
        Write-Output "PASS $edition clean defaults, actual Ctrl+1..4 registration and exit release"
    }
}
$legacy = Get-Content -LiteralPath "$work/Lite/settings.defaults.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$legacy.CaptureHotkey = 'Ctrl+Shift+F23'
$legacy.TranslateHotkey = 'Ctrl+Shift+F21'
$legacy.OcrHotkey = 'Ctrl+Shift+F22'
$delay = ($legacy.ExtraHotkeys.PSObject.Properties | Select-Object -First 1).Name
$legacy.ExtraHotkeys.$delay = 'Ctrl+Shift+F24'
$legacy.DelayedCaptureSeconds = 10
$legacy.HistoryEnabled = $false
$legacy.TranslationTarget = 'ja'
$legacy | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath "$profileRoot/settings.json" -Encoding UTF8
@'
{"Services":[
    {"Key":"p","Name":"Old OCR","Directory":"bundled\\plugin.com.pot-app.paddle","Kind":"recognize","Enabled":true,"LocalOnly":true},
    {"Key":"x","Name":"Unknown","Directory":"installed/other","Kind":"translate","Enabled":true},
    {"Key":"g","Name":"Old Google","Directory":"bundled/plugin.pot-google-translate","Kind":"translate","Enabled":false,"ProtectedConfig":"skip-fixture"}
]}
'@ | Set-Content -LiteralPath "$profileRoot/plugin-services.json" -Encoding UTF8
function Get-LegacyHashes {
    (Get-FileHash -LiteralPath @("$profileRoot/settings.json","$profileRoot/plugin-services.json")).Hash -join ','
}
$original = Get-LegacyHashes
$native = "$profileRoot/native-v1/settings.json"
$nativeHash = $null
$services = "$profileRoot/native-v1/services.json"
$serviceHash = $null
function Get-ServicePreview([int]$ProcessId,[IntPtr]$List) {
    [NativeCheck]::Post($List,0x111,418)
    Wait-NativeCondition { [NativeCheck]::WithControl($ProcessId,431) -ne [IntPtr]::Zero } 'legacy preview'
    $dialog = [NativeCheck]::WithControl($ProcessId,431)
    Wait-NativeCondition { [NativeCheck]::Read($dialog,431).Length -gt 0 } 'preview loaded'
    return $dialog
}
function Close-ServicePreview([IntPtr]$Dialog,[int]$Button) {
    [NativeCheck]::Post($Dialog,0x111,$Button)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($Dialog) } 'preview closed'
}
$sequence = @('Lite','Standard','Lite','Standard')
if ($PreviousStandard) {
    # Only use a trusted, already extracted native preview supporting --isolated.
    $previous = Get-Item -LiteralPath $PreviousStandard
    if (!(Test-Path -LiteralPath "$previous/services.defaults.json") -or
        (Get-FileHash -LiteralPath "$previous/VOFELO.exe").Hash -eq (Get-FileHash -LiteralPath "$work/Standard/VOFELO.exe").Hash) {
        throw 'Expected a different native Standard preview'
    }
    $sequence = @('Lite','Previous','Standard','Lite','Standard','Previous','Standard')
}
foreach ($edition in $sequence) {
    $directory = if ($edition -eq 'Previous') { $previous.FullName } else { "$work/$edition" }
    $start = [Diagnostics.ProcessStartInfo]::new("$directory/VOFELO.exe",'--isolated --settings')
    $start.UseShellExecute = $false
    $start.EnvironmentVariables['LOCALAPPDATA'] = $work.FullName
    $app = [Diagnostics.Process]::Start($start)
    $window = [IntPtr]::Zero
    try {
        Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,320) -ne [IntPtr]::Zero } "$edition settings"
        $window = [NativeCheck]::FindWindow($hostClass,'VOFELO Native Test')
        $ownerId = 0
        $null = [NativeCheck]::GetWindowThreadProcessId($window,[ref]$ownerId)
        if ($ownerId -ne $app.Id) { throw 'Wrong isolated host' }
        $dialog = [NativeCheck]::WithControl($app.Id,320)
        if ([NativeCheck]::Read($dialog,320) -ne 'Ctrl+Shift+F23' -or
            [NativeCheck]::Read($dialog,323) -ne 'Ctrl+Shift+F24' -or
            [NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($dialog,321)) -or
            [NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($dialog,322))) {
            throw 'Bundle defaults overrode user settings'
        }
        $prefs = Get-Content -LiteralPath $native -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($prefs.source -ne 'legacy-user' -or $prefs.DelayedCaptureSeconds -ne 10 -or
            $prefs.TranslationTarget -ne 'ja' -or $prefs.HistoryEnabled) { throw 'Migration mismatch' }
        if (!$nativeHash) { $nativeHash = (Get-FileHash -LiteralPath $native).Hash }
        [NativeCheck]::Post($dialog,0x111,305)
        Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,401) -ne [IntPtr]::Zero } 'services'
        $list = [NativeCheck]::WithControl($app.Id,401)
        if ($edition -ne 'Lite') {
            if ([NativeCheck]::Items($list,401) -ne 5) { throw 'Missing bundled services' }
            if (!$serviceHash) {
                $preview = Get-ServicePreview $app.Id $list
                $report = [NativeCheck]::Read($preview,431)
                if ($report -notmatch 'Old OCR' -or $report -notmatch 'Old Google' -or $report -match 'skip-fixture' -or
                    ![NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($preview,1))) {
                    throw 'Incorrect preview or leaked protected config'
                }
                Close-ServicePreview $preview 2
                if (Test-Path -LiteralPath $services) { throw 'Cancellation wrote a catalog' }
                $preview = Get-ServicePreview $app.Id $list
                Close-ServicePreview $preview 1
                Wait-NativeCondition { Test-Path -LiteralPath $services } 'import persisted'
                $catalog = Get-Content -LiteralPath $services -Raw -Encoding UTF8 | ConvertFrom-Json
                if (($catalog.instances.key -join ',') -ne 'paddle,deepseek,anki,volcengine,google' -or
                    $catalog.instances[4].enabled -or !$catalog.instances[0].enabled -or
                    $catalog.instances[4].config -ne '{}') { throw 'Imported settings mismatch' }
                $serviceHash = (Get-FileHash -LiteralPath $services).Hash
                $preview = Get-ServicePreview $app.Id $list
                if ([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($preview,1))) {
                    throw 'Repeated import would rewrite services'
                }
                Close-ServicePreview $preview 2
                Write-Output 'PASS service migration preview, cancellation, explicit import and idempotence'
            } else {
                if (![NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($list,404))) {
                    throw 'Bundled service unavailable on return to Standard'
                }
                [NativeCheck]::Click($list,406)
                [NativeCheck]::Click($list,405)
            }
        } elseif (!$serviceHash) {
            if ([NativeCheck]::Items($list,401) -ne 0) { throw 'Unexpected Lite services' }
            $preview = Get-ServicePreview $app.Id $list
            if ([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($preview,1))) {
                throw 'Lite offered to import unmatched services'
            }
            Close-ServicePreview $preview 2
        } else {
            foreach ($control in 403,404,407) {
                if ([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($list,$control))) {
                    throw 'Unavailable service action in Lite'
                }
            }
            [NativeCheck]::Click($list,406)
            $catalog = Get-Content -LiteralPath $services -Raw -Encoding UTF8 | ConvertFrom-Json
            if (($catalog.instances.key -join ',') -ne 'deepseek,paddle,anki,volcengine,google' -or
                ($catalog.instances.enabled -join ',') -ne 'True,True,False,True,False') {
                throw 'Lite edit lost settings for Standard'
            }
            $serviceHash = (Get-FileHash -LiteralPath $services).Hash
            Write-Output 'PASS Lite reorder preserved disabled and enabled Standard services'
        }
        [NativeCheck]::Post($list,0x111,2)
        Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($list) } 'services closed'
    } finally {
        if (!$app.HasExited -and $window -ne [IntPtr]::Zero -and $ownerId -eq $app.Id) {
            [NativeCheck]::Post($window,16,0)
        }
        if (!$app.WaitForExit(5000)) { $app.Kill(); throw 'Isolated child failed to exit' }
        $app.Dispose()
    }
    if ((Get-LegacyHashes) -ne $original -or (Get-FileHash -LiteralPath $native).Hash -ne $nativeHash -or
        ($serviceHash -and (Get-FileHash -LiteralPath $services).Hash -ne $serviceHash)) {
        throw 'Profile changed during edition switch'
    }
    Write-Output "PASS $edition isolated startup, user shortcuts, delay, history, target and profile preservation"
}
