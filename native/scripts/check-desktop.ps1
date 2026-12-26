# Explicit desktop check. Does not send system-wide input or change the clipboard.
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',[switch]$Standard,[switch]$PackagedOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out/build/win-x64/$Configuration/VOFELO.exe"
$work = New-Item -ItemType Directory -Path (Join-Path $root ("out/ui-check-" + [guid]::NewGuid()))
$bundle = New-Item -ItemType Directory -Path (Join-Path $work.FullName 'preview')
if ($Standard) {
    $archive = "$root/out/VOFELO-native-standard-preview-win-x64.zip"
    & "$PSScriptRoot/check-package.ps1" -Archive $archive -Edition Standard
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::ExtractToDirectory($archive,$bundle.FullName)
    $settings = Get-Content -LiteralPath "$bundle/settings.defaults.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    $settings.TranslateHotkey = 'Ctrl+Shift+F21'
    $settings.OcrHotkey = 'Ctrl+Shift+F22'
} elseif ($PackagedOnly -or ($Configuration -eq 'Release' -and (Test-Path -LiteralPath "$root/out/VOFELO-native-preview-win-x64.zip") -and
    (Get-Item -LiteralPath "$root/out/VOFELO-native-preview-win-x64.zip").LastWriteTimeUtc -ge (Get-Item -LiteralPath $exe).LastWriteTimeUtc)) {
    $archive = "$root/out/VOFELO-native-preview-win-x64.zip"
    & "$PSScriptRoot/check-package.ps1" -Archive $archive -Edition Lite
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::ExtractToDirectory($archive,$bundle.FullName)
    $settings = Get-Content -LiteralPath "$bundle/settings.defaults.json" -Raw -Encoding UTF8 | ConvertFrom-Json
} else {
    Copy-Item -LiteralPath $exe -Destination $bundle.FullName
    Copy-Item -LiteralPath "$root/out/build/win-x64/$Configuration/vofelo-js.exe" -Destination $bundle.FullName
    $settings = Get-Content -LiteralPath "$root/assets/settings.defaults.json" -Raw -Encoding UTF8 | ConvertFrom-Json
}
$settings.CaptureHotkey = 'Ctrl+Shift+F23'
$delayName = ($settings.ExtraHotkeys.PSObject.Properties | Select-Object -First 1).Name
$settings.ExtraHotkeys.$delayName = 'Ctrl+Shift+F24'
$settings | ConvertTo-Json | Set-Content -LiteralPath "$($bundle.FullName)/settings.defaults.json" -Encoding UTF8
. "$PSScriptRoot/desktop-controls.ps1"
function Get-TestDialog {
    $app.Refresh()
    return $app.MainWindowHandle
}
$start = [Diagnostics.ProcessStartInfo]::new((Join-Path $bundle.FullName 'VOFELO.exe'),'--isolated --settings')
$start.UseShellExecute = $false
$start.EnvironmentVariables['LOCALAPPDATA'] = $work.FullName
$hostClass='VOFELO.Native.Host'
if([NativeCheck]::FindWindow($hostClass,'VOFELO Native Test') -ne [IntPtr]::Zero){throw 'Isolated session in use'}
$app = [Diagnostics.Process]::Start($start)
$window = [IntPtr]::Zero
try {
    Wait-NativeCondition { (Get-TestDialog) -ne [IntPtr]::Zero } 'settings'
    $window = [NativeCheck]::FindWindow($hostClass,'VOFELO Native Test')
    $ownerId = 0
    $null = [NativeCheck]::GetWindowThreadProcessId($window,[ref]$ownerId)
    if($ownerId -ne $app.Id){throw 'Unexpected host'}
    $dialog = Get-TestDialog
    if([NativeCheck]::Read($dialog,320) -ne 'Ctrl+Shift+F23'){throw 'Bad defaults'}
    if($Standard){
        foreach($id in 320..323){
            if(![NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($dialog,$id))){throw 'Missing Standard shortcut'}
        }
        [NativeCheck]::Post($dialog,0x111,305)
        Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,401) -ne [IntPtr]::Zero } 'Standard services'
        $services=[NativeCheck]::WithControl($app.Id,401)
        if([NativeCheck]::Items($services,401) -ne 5){throw 'Standard service count'}
        [NativeCheck]::Preview($services,"$work/services.png")
        foreach ($tab in @(442,443,444,441,440)) {
            [NativeCheck]::Click($services,$tab)
            $expected = if ($tab -eq 440) {5} elseif ($tab -eq 441) {2} else {1}
            if ([NativeCheck]::Items($services,401) -ne $expected) {throw "Wrong count in category $tab"}
        }
        # Read the form from the bundled manifest without entering credentials or invoking a service.
        [NativeCheck]::Post([NativeCheck]::GetDlgItem($services,401),0x186,1)
        [NativeCheck]::Post($services,0x111,(401 + 0x10000))
        [NativeCheck]::Post($services,0x111,403)
        Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,412) -ne [IntPtr]::Zero } 'DeepSeek settings'
        $form=[NativeCheck]::WithControl($app.Id,412)
        if ([NativeCheck]::Read($form,412) -ne 'DeepSeek' -or ![NativeCheck]::IsWindowVisible([NativeCheck]::GetDlgItem($form,413))) {throw 'Missing DeepSeek fields'}
        [NativeCheck]::Preview($form,"$work/deepseek.png")
        [NativeCheck]::Post($form,0x111,2)
        Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($form) } 'cancel plugin settings'
        [NativeCheck]::Post([NativeCheck]::GetDlgItem($services,401),0x186,0)
        [NativeCheck]::Post($services,0x111,(401 + 0x10000))
        Wait-NativeCondition { ![NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($services,405)) } 'first service selected'
        Write-Output "PASS all service categories and bundled DeepSeek form. Previews in $work"
        [NativeCheck]::Click($services,406)
        [NativeCheck]::Click($services,404)
        $saved = Get-Content -Raw -Encoding UTF8 -LiteralPath "$work/VOFELO-Test/native-v1/services.json" | ConvertFrom-Json
        if($saved.instances[1].key -ne 'google' -or $saved.instances[1].enabled -or $saved.instances[2].enabled){throw 'Service order or defaults'}
        [NativeCheck]::Click($services,405)
        [NativeCheck]::Click($services,404)
        [NativeCheck]::Click($services,407)
        if([NativeCheck]::Items($services,401) -ne 6){throw 'Service instance clone'}
        [NativeCheck]::Post($services,0x111,2)
        Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($services) } 'Standard services close'
        [NativeCheck]::Post($dialog,0x111,305)
        Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,401) -ne [IntPtr]::Zero } 'Standard services reopen'
        $services=[NativeCheck]::WithControl($app.Id,401)
        if([NativeCheck]::Items($services,401) -ne 6){throw 'Instance was not persisted'}
        [NativeCheck]::Post($services,0x111,2)
        Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($services) } 'Standard dialog close'
        Push-Location $work.FullName
        try {
            $probe = if ($PackagedOnly) { "$root/tools/services_check.exe" } else { "$root/out/build/win-x64/Release/services_check.exe" }
            & $probe $bundle.FullName
            if($LASTEXITCODE){throw 'Extracted OCR fixture failed'}
        } finally {Pop-Location}
        Write-Output 'PASS extracted Standard, four enabled actions, five services, order, toggles, instance persistence and real offline OCR'
        return
    }
    if([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($dialog,321))){ throw 'Lite translation enabled' }
    [NativeCheck]::Preview($dialog,"$($work.FullName)\settings.png")
    [NativeCheck]::Click($dialog,302)
    [NativeCheck]::Preview($dialog,"$($work.FullName)\general.png")
    $mode=[NativeCheck]::Read($dialog,349)
    if (!$mode) { throw 'Missing proxy summary' }
    [NativeCheck]::Post($dialog,0x111,357)
    Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,421) -ne [IntPtr]::Zero } 'proxy dialog'
    $proxy=[NativeCheck]::WithControl($app.Id,421)
    if([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($proxy,425))){throw 'System proxy should have no username'}
    [NativeCheck]::Post([NativeCheck]::GetDlgItem($proxy,421),0x14e,1)
    [NativeCheck]::Post($proxy,0x111,1)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($proxy) } 'close proxy'
    Wait-NativeCondition { [NativeCheck]::Read($dialog,349) -ne $mode } 'proxy draft summary'
    $direct=[NativeCheck]::Read($dialog,349)
    [NativeCheck]::Post($dialog,0x111,357)
    Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,421) -ne [IntPtr]::Zero } 'reopen proxy'
    $proxy=[NativeCheck]::WithControl($app.Id,421)
    [NativeCheck]::Post([NativeCheck]::GetDlgItem($proxy,421),0x14e,0)
    [NativeCheck]::Post($proxy,0x111,2)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($proxy) } 'cancel proxy'
    if ([NativeCheck]::Read($dialog,349) -ne $direct) { throw 'Proxy cancel changed draft' }
    [NativeCheck]::Post($dialog,0x111,305)
    Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,401) -ne [IntPtr]::Zero } 'services dialog'
    $services=[NativeCheck]::WithControl($app.Id,401)
    if([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($services,404))){throw 'Unexpected bundled service'}
    [NativeCheck]::Post($services,0x111,2)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($services) } 'close services'
    Write-Output 'PASS system proxy and empty Lite services'
    [NativeCheck]::Click($dialog,301)
    if([NativeCheck]::GetForegroundWindow() -ne $dialog){
        $null = [NativeCheck]::SetForegroundWindow($dialog)
        Start-Sleep -Milliseconds 150
    }
    if([NativeCheck]::GetForegroundWindow() -ne $dialog){
        Add-Type -AssemblyName UIAutomationClient
        $automation = [System.Windows.Automation.AutomationElement]::FromHandle([NativeCheck]::GetDlgItem($dialog,323))
        try { $automation.SetFocus() } catch [System.InvalidOperationException] {}
        Start-Sleep -Milliseconds 150
    }
    $hasFocus = [NativeCheck]::GetForegroundWindow() -eq $dialog
    if($hasFocus) {
        [NativeCheck]::Focus($dialog,323)
        [NativeCheck]::Post($window,0x312,1)
        Wait-NativeCondition { [NativeCheck]::Read($dialog,323) -eq 'Ctrl+Shift+F23' } 'duplicate shortcut'
        if([NativeCheck]::Owned('VOFELO.Native.Selection',$app.Id) -ne [IntPtr]::Zero){throw 'Shortcut opened capture while recording'}
        [NativeCheck]::Click($dialog,1)
        if(![NativeCheck]::IsWindowVisible([NativeCheck]::GetDlgItem($dialog,333))){throw 'Missing conflict'}
        Write-Output 'PASS registered shortcut recording and duplicate warning'
    } else {Write-Output 'SKIP recording shortcut because dialog is not foreground'}
    [NativeCheck]::Click($dialog,343)
    [NativeCheck]::Click($dialog,342)
    if([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($dialog,320))){throw 'Reset enabled keys'}
    [NativeCheck]::Click($dialog,1)
    $saved=Get-Content -LiteralPath "$($work.FullName)/VOFELO-Test/native-v1/settings.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    if($saved.bindings.capture.enabled -or $saved.bindings.delay.key -ne 'Ctrl+D4'){throw 'Save failed'}
    if ($saved.ProxyMode -ne 'Direct') { throw 'Proxy mode not committed' }
    Write-Output 'PASS proxy summary, draft, cancel and save'
    [NativeCheck]::Post($dialog,16,0)
    Wait-NativeCondition { (Get-TestDialog) -eq [IntPtr]::Zero } 'hide'
    $second = [Diagnostics.Process]::Start($start)
    try { if(!$second.WaitForExit(3000) -or $second.ExitCode){throw 'Second instance'} }
    finally {$second.Dispose()}
    Wait-NativeCondition { (Get-TestDialog) -ne [IntPtr]::Zero } 'reactivation'
    [NativeCheck]::Post($window,0x111,2)
    function Wait-Selection {
        Wait-NativeCondition {
            $failure = [NativeCheck]::FindWindow('#32770','VOFELO')
            if ($failure -ne [IntPtr]::Zero) {
                $failurePid = 0
                $null = [NativeCheck]::GetWindowThreadProcessId($failure,[ref]$failurePid)
                if ($failurePid -eq $app.Id) { throw ("Capture failed: "+[NativeCheck]::MessageText($failure)) }
            }
            [NativeCheck]::IsWindowVisible([NativeCheck]::Owned('VOFELO.Native.Selection',$app.Id))
        } 'capture overlay'
        return [NativeCheck]::Owned('VOFELO.Native.Selection',$app.Id)
    }
    $overlay = Wait-Selection
    [NativeCheck]::Post($overlay,0x100,27)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($overlay) } 'escape'
    [NativeCheck]::Post($window,0x111,2)
    $overlay = Wait-Selection
    [NativeCheck]::Drag($overlay,40,40,240,180)
    [NativeCheck]::Drag($overlay,100,100,110,105)
    Wait-NativeCondition { [NativeCheck]::IsWindowVisible([NativeCheck]::GetDlgItem($overlay,801)) } 'editor action'
    [NativeCheck]::Post($overlay,0x100,13)
    Wait-NativeCondition { [NativeCheck]::IsWindowVisible([NativeCheck]::Owned('VOFELO.Native.Editor',$app.Id)) } 'editor'
    $editor = [NativeCheck]::Owned('VOFELO.Native.Editor',$app.Id)
    Wait-NativeCondition { [NativeCheck]::IsWindowVisible([NativeCheck]::GetDlgItem($editor,500)) } 'visible canvas'
    if ([NativeCheck]::WindowText($editor) -notmatch '200 . 140'){throw 'Unexpected selection size'}
    $canvas = [NativeCheck]::GetDlgItem($editor,500)
    [NativeCheck]::Click($editor,503)
    [NativeCheck]::Drag($canvas,300,150,400,250)
    [NativeCheck]::Click($editor,501)
    [NativeCheck]::Click($editor,505)
    [NativeCheck]::Drag($canvas,300,150,400,250)
    [NativeCheck]::Click($editor,516)
    if ([NativeCheck]::WindowText($editor) -match '200 . 140'){throw 'Crop did not apply'}
    [NativeCheck]::Click($editor,501)
    if ([NativeCheck]::WindowText($editor) -notmatch '200 . 140'){throw 'Undo crop failed'}
    [NativeCheck]::Click($editor,510)
    Wait-NativeCondition { [NativeCheck]::Owned('VOFELO.Native.Pin',$app.Id) -ne [IntPtr]::Zero } 'pin'
    $pin = [NativeCheck]::Owned('VOFELO.Native.Pin',$app.Id)
    [NativeCheck]::Post($editor,16,0)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($editor) } 'close editor'
    if(![NativeCheck]::IsWindowVisible($pin)){throw 'Pin lost after editor closed'}
    [NativeCheck]::Post($pin,0x100,27)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($pin) } 'pin escape'
    [NativeCheck]::Post($window,0x111,3)
    $overlay = Wait-Selection
    Wait-NativeCondition { [NativeCheck]::IsWindowVisible([NativeCheck]::GetDlgItem($overlay,804)) } 'delayed fullscreen tools'
    [NativeCheck]::Click($overlay,803)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($overlay) } 'cancel delayed capture'
    Write-Output 'PASS delayed full-screen capture and toolbar'
    foreach($mode in @('Scroll','Recording')) {
        [NativeCheck]::Post($window,0x111,2)
        $overlay = Wait-Selection
        [NativeCheck]::Drag($overlay,40,40,240,180)
        $key = if($mode -eq 'Scroll'){76}else{71}
        if($mode -eq 'Recording'){ [NativeCheck]::Click($overlay,805) }
        else { [NativeCheck]::Post($overlay,0x100,$key) }
        Wait-NativeCondition { [NativeCheck]::IsWindowVisible([NativeCheck]::Owned("VOFELO.Native.$mode",$app.Id)) } $mode
        $bar = [NativeCheck]::Owned("VOFELO.Native.$mode",$app.Id)
        if($mode -eq 'Scroll'){
            [NativeCheck]::Click($bar,603)
            [NativeCheck]::Click($bar,605)
            Wait-NativeCondition { [NativeCheck]::IsWindowVisible([NativeCheck]::Owned('VOFELO.Native.Editor',$app.Id)) } 'scroll to editor'
            [NativeCheck]::Post([NativeCheck]::Owned('VOFELO.Native.Editor',$app.Id),16,0)
            Wait-NativeCondition { [NativeCheck]::Owned('VOFELO.Native.Editor',$app.Id) -eq [IntPtr]::Zero } 'close scroll editor'
        }else{
            [NativeCheck]::Post($bar,16,0)
        }
        Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($bar) } 'close bar'
        Write-Output "PASS $mode controls"
    }
    [NativeCheck]::Post($window,0x111,5)
    Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,512) -ne [IntPtr]::Zero } 'translation input'
    $translation=[NativeCheck]::WithControl($app.Id,512)
    [NativeCheck]::Post($translation,16,0)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($translation) } 'close translation'
    [NativeCheck]::Post($window,0x111,6)
    $overlay=Wait-Selection
    [NativeCheck]::Drag($overlay,40,40,240,180)
    [NativeCheck]::Click($overlay,801)
    Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,512) -ne [IntPtr]::Zero } 'OCR result'
    $ocr=[NativeCheck]::WithControl($app.Id,512)
    Wait-NativeCondition { [NativeCheck]::Read($ocr,513).Length -gt 0 } 'missing service message'
    if([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($ocr,517))){throw 'Unexpected OCR text'}
    [NativeCheck]::Post($ocr,16,0)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($ocr) } 'close OCR'
    Write-Output 'PASS translation and OCR in Lite without services'
    $profileRoot = "$($work.FullName)/VOFELO-Test/native-v1"
    $fixture = New-Item -ItemType Directory -Path "$profileRoot/plugins/org.example.local/1.0.0" -Force
    '{"schemaVersion":1,"apiVersion":1,"id":"org.example.local","version":"1.0.0","name":"Fixture","kind":"translate","runtime":"js","entry":"main.js"}' | Set-Content -LiteralPath "$fixture/plugin.json" -Encoding UTF8
    'export function translate(ctx,input){return {text:input.text+"!"}}' | Set-Content -LiteralPath "$fixture/main.js" -Encoding ASCII
    '{"schemaVersion":1,"instances":[{"id":"org.example.local","version":"1.0.0","key":"a","name":"First","config":"{}","enabled":true},{"id":"org.example.local","version":"1.0.0","key":"b","name":"Second","config":"{}","enabled":true}]}' | Set-Content -LiteralPath "$profileRoot/services.json" -Encoding UTF8
    [NativeCheck]::Post($window,0x111,5)
    Wait-NativeCondition { [NativeCheck]::WithControl($app.Id,512) -ne [IntPtr]::Zero } 'translation fixture'
    $translation=[NativeCheck]::WithControl($app.Id,512)
    [NativeCheck]::Write($translation,506,'sample')
    [NativeCheck]::Click($translation,511)
    $cards=[NativeCheck]::GetDlgItem($translation,520)
    Wait-NativeCondition { [NativeCheck]::Read($cards,1004) -eq 'sample!' -and [NativeCheck]::Read($cards,1009) -eq 'sample!' } 'two results'
    [NativeCheck]::Click($cards,1000)
    if([NativeCheck]::IsWindowVisible([NativeCheck]::GetDlgItem($cards,1004)) -or ![NativeCheck]::IsWindowVisible([NativeCheck]::GetDlgItem($cards,1009))){throw 'Fold result'}
    [NativeCheck]::Post($translation,16,0)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($translation) } 'close fixture'
    Write-Output 'PASS two concurrent offline results and independent folding'
    Write-Output "PASS preferences, second instance, capture, cancellation, editor gesture, crop, undo and pin. Previews in $work"
} finally {
    if(!$app.HasExited -and $window -ne [IntPtr]::Zero -and $ownerId -eq $app.Id){
        [NativeCheck]::Post($window,16,0)
    }
    if(!$app.WaitForExit(3000)){$app.Kill(); throw 'Isolated child failed to exit'}
    $app.Dispose()
}
