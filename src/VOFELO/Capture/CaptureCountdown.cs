using System;
using System.Diagnostics;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using Screen=System.Windows.Forms.Screen;

namespace VOFELO;

internal static class CaptureCountdown
{
    [DllImport("user32.dll")] private static extern int GetWindowLongW(IntPtr hwnd,int index);
    [DllImport("user32.dll")] private static extern int SetWindowLongW(IntPtr hwnd,int index,int value);
    [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr hwnd,IntPtr after,int x,int y,int width,int height,uint flags);
    [DllImport("dwmapi.dll")] private static extern int DwmFlush();

    internal static async Task WaitAsync(Screen screen,int seconds,CancellationToken token)
    {
        var label=CaptureKeys.Description($"{seconds} 秒后截图");
        label.FontSize=24;
        label.HorizontalAlignment=HorizontalAlignment.Right;
        label.VerticalAlignment=VerticalAlignment.Bottom;
        var overlays=new List<Window>();
        try
        {
            foreach(var monitor in Screen.AllScreens)
            {
                var bounds=monitor.Bounds;
                double scale=CaptureWindow.GetDpi(monitor)/96d;
                var outline=new Border {BorderBrush=Brushes.DodgerBlue,BorderThickness=new Thickness(2),SnapsToDevicePixels=true};
                if(monitor.DeviceName==screen.DeviceName)
                {
                    var work=monitor.WorkingArea;
                    label.Margin=new Thickness(0,0,(bounds.Right-work.Right)/scale+18,(bounds.Bottom-work.Bottom)/scale+18);
                    outline.Child=label;
                }
                var overlay=new Window { WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.NoResize,
                    AllowsTransparency=true,Background=Brushes.Transparent,ShowActivated=false,
                    ShowInTaskbar=false,Topmost=true,Focusable=false,IsHitTestVisible=false,
                    Left=bounds.Left/scale,Top=bounds.Top/scale,Width=bounds.Width/scale,Height=bounds.Height/scale,Content=outline };
                overlay.SourceInitialized+=(_,_)=>{
                    var hwnd=new WindowInteropHelper(overlay).Handle;
                    SetWindowLongW(hwnd,-20,GetWindowLongW(hwnd,-20)|0x08000000|0x20);
                    SetWindowPos(hwnd,new IntPtr(-1),bounds.Left,bounds.Top,bounds.Width,bounds.Height,0x10);
                };
                overlays.Add(overlay);
                overlay.Show();
            }
            var clock=Stopwatch.StartNew();
            while(true)
            {
                token.ThrowIfCancellationRequested();
                double remaining=seconds*1000-clock.Elapsed.TotalMilliseconds;
                if(remaining<=0)break;
                int shown=(int)Math.Ceiling(remaining/1000);
                label.Text=$"{shown} 秒后截图";
                await Task.Delay((int)Math.Ceiling(remaining-(shown-1)*1000),token);
            }
        }
        finally { foreach(var overlay in overlays)overlay.Close(); }
        DwmFlush();
    }
}
