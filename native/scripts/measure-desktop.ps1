# Isolated process, no global key injection, clipboard changes or screenshot files.
param([ValidateRange(3,50)][int]$Samples = 12)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$work = New-Item -ItemType Directory -Path (Join-Path $root ('out/measure-' + [guid]::NewGuid()))
$exe = Join-Path $work.FullName 'VOFELO.exe'
Copy-Item -LiteralPath "$root/out/build/win-x64/Release/VOFELO.exe" -Destination $exe
$defaults = Get-Content -LiteralPath "$root/assets/settings.defaults.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$defaults.CaptureHotkey = 'Ctrl+Shift+F23'
$key = ($defaults.ExtraHotkeys.PSObject.Properties | Select-Object -First 1).Name
$defaults.ExtraHotkeys.$key = 'Ctrl+Shift+F24'
$defaults | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 -LiteralPath "$work/settings.defaults.json"
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class ProfileCheck {
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window,out int owner);
 [DllImport("user32.dll")] static extern bool PostMessage(IntPtr window,uint msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll")] public static extern int GetSystemMetrics(int id);
 [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process, uint flag);
 public static void Send(IntPtr window,int pid,uint message,int w) {
     int owner;
     if(GetWindowThreadProcessId(window,out owner)==0 || owner!=pid ||
        !PostMessage(window,message,(IntPtr)w,IntPtr.Zero))throw new InvalidOperationException("Test session lost");
 }
}
'@
function Get-Percentile($Values,$Fraction) {
    $ordered = @($Values | Sort-Object)
    return $ordered[[Math]::Ceiling($ordered.Count*$Fraction)-1]
}
$start = [Diagnostics.ProcessStartInfo]::new($exe,'--isolated')
$start.UseShellExecute = $false
$start.EnvironmentVariables['LOCALAPPDATA'] = $work.FullName
$rows = @()
for($i=0; $i -lt $Samples; $i++) {
    if([ProfileCheck]::FindWindow('VOFELO.Native.Host','VOFELO Native Test') -ne [IntPtr]::Zero){throw 'Busy'}
    $hwnd=[IntPtr]::Zero
    $watch=[Diagnostics.Stopwatch]::StartNew()
    $app=[Diagnostics.Process]::Start($start)
    try {
        if(!$app.WaitForInputIdle(5000)){throw 'Startup timed out'}
        do {
            $hwnd=[ProfileCheck]::FindWindow('VOFELO.Native.Host','VOFELO Native Test')
            if($watch.ElapsedMilliseconds -gt 5000){throw 'No host window'}
        } while($hwnd -eq [IntPtr]::Zero)
        $startup=$watch.ElapsedMilliseconds
        Start-Sleep -Milliseconds 200
        $app.Refresh()
        $memory=[Math]::Round($app.WorkingSet64 / 1MB,2)
        $gdi=[ProfileCheck]::GetGuiResources($app.Handle,0)
        $times=@()
        $handles=@()
        for($k=0;$k -lt 4;$k++){
            $watch.Restart()
            [ProfileCheck]::Send($hwnd,$app.Id,0x111,2)
            do {
                $selection=[ProfileCheck]::FindWindow('VOFELO.Native.Selection','VOFELO Capture')
                if($watch.ElapsedMilliseconds -gt 5000){throw 'Overlay timeout'}
                if(![ProfileCheck]::IsWindowVisible($selection)){Start-Sleep -Milliseconds 1}
            } while(![ProfileCheck]::IsWindowVisible($selection))
            $times+=$watch.ElapsedMilliseconds
            [ProfileCheck]::Send($selection,$app.Id,16,0)
            while([ProfileCheck]::IsWindowVisible($selection)){
                Start-Sleep -Milliseconds 5
                if($watch.ElapsedMilliseconds -gt 8000){throw 'Close timeout'}
            }
            Start-Sleep -Milliseconds 100
            $handles += [int][ProfileCheck]::GetGuiResources($app.Handle,0)
        }
        $rows+=[pscustomobject]@{startupMs=$startup;firstMs=$times[0];warmMs=$times[1..3];idleMiB=$memory;warmGdiDelta=($handles[3]-$handles[0]);gdiDelta=([int][ProfileCheck]::GetGuiResources($app.Handle,0)-[int]$gdi)}
    } finally {
        if(!$app.HasExited -and $hwnd -ne [IntPtr]::Zero){[ProfileCheck]::Send($hwnd,$app.Id,16,0)}
        if(!$app.WaitForExit(5000)){$app.Kill();throw 'Test child failed to exit'}
        $app.Dispose()
    }
}
$rows | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath "$work/metrics.json" -Encoding UTF8
Write-Output ("Samples={0} Display={1}x{2} OS={3}" -f $Samples,[ProfileCheck]::GetSystemMetrics(78),[ProfileCheck]::GetSystemMetrics(79),[Environment]::OSVersion.Version)
foreach($name in @('startupMs','firstMs','warmMs','idleMiB','gdiDelta','warmGdiDelta')){
    $values=@($rows | ForEach-Object { $_.$name })
    Write-Output ("{0} N={1} Median={2} P95={3}" -f $name,$values.Count,(Get-Percentile $values 0.5),(Get-Percentile $values 0.95))
}
