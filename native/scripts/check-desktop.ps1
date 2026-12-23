# Explicit desktop check. Does not send system-wide input or change the clipboard.
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out/build/win-x64/$Configuration/VOFELO.exe"
$work = New-Item -ItemType Directory -Path (Join-Path $root ("out/ui-check-" + [guid]::NewGuid()))
$bundle = New-Item -ItemType Directory -Path (Join-Path $work.FullName 'preview')
Copy-Item -LiteralPath $exe -Destination $bundle.FullName
$settings = Get-Content -LiteralPath "$root/assets/settings.defaults.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$settings.CaptureHotkey = 'Ctrl+Shift+F23'
$delayName = ($settings.ExtraHotkeys.PSObject.Properties | Select-Object -First 1).Name
$settings.ExtraHotkeys.$delayName = 'Ctrl+Shift+F24'
$settings | ConvertTo-Json | Set-Content -LiteralPath "$($bundle.FullName)/settings.defaults.json" -Encoding UTF8
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Drawing;
using System.Text;
public static class NativeCheck {
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
 [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr parent,int id);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
 [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr hwnd);
 [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd,out int pid);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,StringBuilder text);
 [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll")] static extern bool PostMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr hwnd,IntPtr dc,uint flags);
 [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr hwnd,out Rectangle rect);
 public static void Post(IntPtr hwnd,uint msg,int w) {
    if(!PostMessage(hwnd,msg,(IntPtr)w,IntPtr.Zero))throw new Exception("Post failed");
 }
 public static void Focus(IntPtr dialog,int id) {
    SendMessage(dialog,0x28,GetDlgItem(dialog,id),(IntPtr)1);
 }
 public static void Click(IntPtr dialog,int id) {
    SendMessage(GetDlgItem(dialog,id),0xF5,IntPtr.Zero,IntPtr.Zero);
 }
 public static string Read(IntPtr dialog,int id) {
    var text = new StringBuilder(256);
    SendMessage(GetDlgItem(dialog,id),13,(IntPtr)256,text);
    return text.ToString();
 }
 public static void Preview(IntPtr hwnd,string file) {
    Rectangle rect;
    GetClientRect(hwnd,out rect);
    using(var bitmap=new Bitmap(rect.Width,rect.Height)){
      using(var g=Graphics.FromImage(bitmap)){
        var dc=g.GetHdc();
        try { if(!PrintWindow(hwnd,dc,1))throw new Exception("PrintWindow"); }
        finally{g.ReleaseHdc(dc);}
      }
      bitmap.Save(file,System.Drawing.Imaging.ImageFormat.Png);
    }
 }
}
'@
function Wait-NativeCondition([scriptblock]$Predicate,[string]$Label) {
    for ($i=0; $i -lt 100; $i++) {
        if (& $Predicate) {return}
        Start-Sleep -Milliseconds 50
    }
    throw "Timeout: $Label"
}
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
    if([NativeCheck]::IsWindowEnabled([NativeCheck]::GetDlgItem($dialog,321))){ throw 'Lite translation enabled' }
    [NativeCheck]::Preview($dialog,"$($work.FullName)\settings.png")
    [NativeCheck]::Click($dialog,302)
    [NativeCheck]::Preview($dialog,"$($work.FullName)\general.png")
    [NativeCheck]::Click($dialog,301)
    $hasFocus = [NativeCheck]::GetForegroundWindow() -eq $dialog
    if($hasFocus) {
        [NativeCheck]::Focus($dialog,323)
        [NativeCheck]::Post($window,0x312,1)
        Wait-NativeCondition { [NativeCheck]::Read($dialog,323) -eq 'Ctrl+Shift+F23' } 'duplicate shortcut'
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
    [NativeCheck]::Post($dialog,16,0)
    Wait-NativeCondition { (Get-TestDialog) -eq [IntPtr]::Zero } 'hide'
    $second = [Diagnostics.Process]::Start($start)
    try { if(!$second.WaitForExit(3000) -or $second.ExitCode){throw 'Second instance'} }
    finally {$second.Dispose()}
    Wait-NativeCondition { (Get-TestDialog) -ne [IntPtr]::Zero } 'reactivation'
    [NativeCheck]::Post($window,0x111,2)
    Wait-NativeCondition { [NativeCheck]::FindWindow('VOFELO.Native.Selection','VOFELO Capture') -ne [IntPtr]::Zero } 'capture overlay'
    $overlay=[NativeCheck]::FindWindow('VOFELO.Native.Selection','VOFELO Capture')
    $null=[NativeCheck]::GetWindowThreadProcessId($overlay,[ref]$ownerId)
    if($ownerId -ne $app.Id){throw 'Unexpected overlay'}
    [NativeCheck]::Post($overlay,0x100,27)
    Wait-NativeCondition { ![NativeCheck]::IsWindowVisible($overlay) } 'escape'
    Write-Output "PASS preferences, second instance, capture and cancellation. Previews in $work"
} finally {
    if(!$app.HasExited -and $window -ne [IntPtr]::Zero -and $ownerId -eq $app.Id){
        [NativeCheck]::Post($window,16,0)
    }
    if(!$app.WaitForExit(3000)){$app.Kill(); throw 'Isolated child failed to exit'}
    $app.Dispose()
}
