using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
namespace VOFELO;
public static class WindowTheme
{
    [DllImport("dwmapi.dll")] private static extern int DwmSetWindowAttribute(IntPtr hwnd,int attribute,ref int value,int size);
    public static void Apply(Window window)
    {
        var handle=new WindowInteropHelper(window).Handle;
        int enabled=1;
        if(DwmSetWindowAttribute(handle,20,ref enabled,sizeof(int))!=0)
            DwmSetWindowAttribute(handle,19,ref enabled,sizeof(int));
    }
}
