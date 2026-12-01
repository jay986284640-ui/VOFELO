using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Windows;
using Forms=System.Windows.Forms;
namespace VOFELO;
internal static class WindowRegions
{
    private delegate bool Visitor(IntPtr window,IntPtr parameter);
    [DllImport("user32.dll")] private static extern bool EnumWindows(Visitor visitor,IntPtr parameter);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] private static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr window,out Bounds bounds);
    [DllImport("dwmapi.dll")] private static extern int DwmGetWindowAttribute(IntPtr window,int attribute,out Bounds bounds,int size);
    [DllImport("dwmapi.dll",EntryPoint="DwmGetWindowAttribute")] private static extern int GetCloaked(IntPtr window,int attribute,out int value,int size);
    [StructLayout(LayoutKind.Sequential)] private struct Bounds { public int Left,Top,Right,Bottom; }
    internal static Rect Recommend(IReadOnlyList<Rect> windows,Point pixel,Rect monitor)
    {
        foreach(var window in windows)
        {
            if(pixel.X>=window.Left && pixel.X<window.Right && pixel.Y>=window.Top && pixel.Y<window.Bottom)
                return Rect.Intersect(window,monitor);
        }
        return monitor;
    }
    // EnumWindows returns top-level windows in screen stacking order. Capture before showing the overlay.
    public static List<Rect> Snapshot(System.Drawing.Rectangle virtualBounds,double scale)
    {
        var regions=new List<Rect>();
        EnumWindows((window,_)=>
        {
            if(!IsWindowVisible(window)||IsIconic(window))return true;
            if(GetCloaked(window,14,out int cloaked,sizeof(int))==0 && cloaked!=0)return true;
            if(DwmGetWindowAttribute(window,9,out var bounds,Marshal.SizeOf<Bounds>())!=0 && !GetWindowRect(window,out bounds))return true;
            int left=Math.Max(bounds.Left,virtualBounds.Left),top=Math.Max(bounds.Top,virtualBounds.Top);
            int right=Math.Min(bounds.Right,virtualBounds.Right),bottom=Math.Min(bounds.Bottom,virtualBounds.Bottom);
            if(right>left && bottom>top)regions.Add(new Rect((left-virtualBounds.Left)/scale,(top-virtualBounds.Top)/scale,(right-left)/scale,(bottom-top)/scale));
            return true;
        },IntPtr.Zero);
        return regions;
    }
}
