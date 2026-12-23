# Windows PowerShell, original 00da201 Lite artifact only. Does not send global input.
param(
    [Parameter(Mandatory)][string]$Executable,
    [ValidateRange(1, 50)][int]$Samples = 5,
    [switch]$IsolatedBuild
)
$ErrorActionPreference = 'Stop'
if (Get-Process VOFELO -ErrorAction SilentlyContinue) { throw 'Close VOFELO first.' }
if (!$IsolatedBuild -and (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run').VOFELO) {
    throw 'Use an isolated account without VOFELO autostart.'
}
$exe = (Resolve-Path -LiteralPath $Executable).Path
if ((Split-Path -Leaf $exe) -ne 'VOFELO.exe') { throw 'Expected VOFELO.exe' }
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Diagnostics;
public static class LegacyProbe {
    delegate bool Callback(IntPtr window, IntPtr param);
    [DllImport("user32.dll")] static extern bool EnumWindows(Callback callback, IntPtr param);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out int process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr window, StringBuilder title, int limit);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr window, uint message, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr window, uint msg, IntPtr w, IntPtr l, uint flags, uint timeout, out IntPtr result);
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int Left, Top, Right, Bottom; }
    public static IntPtr WaitWindow(Process process, bool capture) {
        var clock=Stopwatch.StartNew();
        int id=process.Id;
        while(clock.ElapsedMilliseconds<15000 && !process.HasExited) {
            IntPtr match=IntPtr.Zero;
            EnumWindows(delegate(IntPtr handle, IntPtr param) {
                int owner;
                GetWindowThreadProcessId(handle, out owner);
                if(owner!=id) return true;
                if(capture) {
                    Rect r;
                    if(!IsWindowVisible(handle) || !GetWindowRect(handle,out r) ||
                       r.Right-r.Left<800 || r.Bottom-r.Top<500) return true;
                } else {
                    var title=new StringBuilder(128);
                    GetWindowText(handle,title,128);
                    if(!title.ToString().StartsWith("VOFELO ") || IsWindowVisible(handle)) return true;
                }
                match=handle;
                return false;
            },IntPtr.Zero);
            IntPtr result;
            if(match!=IntPtr.Zero && SendMessageTimeout(match,0,IntPtr.Zero,IntPtr.Zero,2,500,out result)!=IntPtr.Zero)
                return match;
            Thread.Sleep(3);
        }
        throw new TimeoutException(capture ? "No overlay" : "No hidden host");
    }
    public static void Capture(IntPtr handle) {
        if(!PostMessage(handle,0x0312,(IntPtr)1,(IntPtr)0x00310002))
            throw new InvalidOperationException("WM_HOTKEY failed");
    }
}
'@
$profileRoot = Join-Path ([IO.Path]::GetTempPath()) ("vofelo-probe-" + [guid]::NewGuid())
$info = [Diagnostics.ProcessStartInfo]::new($exe)
$info.WorkingDirectory = Split-Path -Parent $exe
$info.UseShellExecute = $false
$info.WindowStyle = 'Hidden'
$info.EnvironmentVariables['LOCALAPPDATA'] = $profileRoot
$info.EnvironmentVariables['DOTNET_BUNDLE_EXTRACT_BASE_DIR'] = Join-Path $profileRoot 'bundle'
for ($i=1; $i -le $Samples; $i++) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $child = [Diagnostics.Process]::Start($info)
    try {
        $hostWindow = [LegacyProbe]::WaitWindow($child, $false)
        $ready = $timer.ElapsedMilliseconds
        Start-Sleep -Seconds 3
        $child.Refresh()
        $workingSet = $child.WorkingSet64
        $timer.Restart()
        [LegacyProbe]::Capture($hostWindow)
        $null = [LegacyProbe]::WaitWindow($child, $true)
        [pscustomobject]@{
            sample=$i
            hostReadyMs=$ready
            workingSetBytes=$workingSet
            overlayVisibleMs=$timer.ElapsedMilliseconds
        }
    } finally {
        if (!$child.HasExited) { $child.Kill(); $null = $child.WaitForExit(5000) }
        $child.Dispose()
    }
}
