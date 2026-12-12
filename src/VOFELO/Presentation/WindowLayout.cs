using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using Forms = System.Windows.Forms;

namespace VOFELO;

internal static class WindowLayout
{
    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr handle, IntPtr after, int x, int y, int width, int height, uint flags);

    internal static void CenterOn(Window window, Forms.Screen screen)
    {
        var handle = new WindowInteropHelper(window).EnsureHandle();
        var area = screen.WorkingArea;
        double scale = CaptureWindow.GetDpi(screen) / 96d;
        // WorkingArea already contains the physical desktop origin. Scale dimensions only.
        int width = Math.Min(area.Width, (int)Math.Round(window.Width * scale));
        int height = Math.Min(area.Height, (int)Math.Round(window.Height * scale));
        const uint keepZOrderAndFocus = 0x0014;
        if (Forms.Screen.FromHandle(handle).DeviceName != screen.DeviceName)
        {
            // Let Windows switch DPI before enforcing minimum dimensions on the new screen.
            window.MinWidth = window.MinHeight = 0;
            SetWindowPos(handle, IntPtr.Zero, area.Left + area.Width / 4, area.Top + area.Height / 4,
                area.Width / 2, area.Height / 2, keepZOrderAndFocus);
        }
        SetWindowPos(handle, IntPtr.Zero, area.Left + (area.Width - width) / 2,
            area.Top + (area.Height - height) / 2, width, height, keepZOrderAndFocus);
    }

    // Capture overlays and pinned images use physical pixel bounds and never opt in.
    internal static void Track(Window window, bool expand = false)
    {
        double minWidth = window.MinWidth, minHeight = window.MinHeight;
        void Fit(bool initial)
        {
            var handle = new WindowInteropHelper(window).Handle;
            if (handle == IntPtr.Zero) return;
            var screen = Forms.Screen.FromHandle(handle);
            var area = screen.WorkingArea;
            var limit = Available(area.Width, area.Height, CaptureWindow.GetDpi(screen));
            window.MinWidth = Math.Min(minWidth, limit.Width);
            window.MinHeight = Math.Min(minHeight, limit.Height);
            window.MaxWidth = limit.Width;
            window.MaxHeight = limit.Height;
            if (initial && expand)
            {
                double scale = Math.Clamp(Math.Min(limit.Width / 1920, limit.Height / 1000), 1, 1.18);
                window.Width = Math.Round(window.Width * scale);
                window.Height = Math.Round(window.Height * scale);
            }
        }

        window.SourceInitialized += (_, _) => Fit(true);
        window.DpiChanged += (_, _) => window.Dispatcher.InvokeAsync(() => Fit(false));
        window.LocationChanged += (_, _) => Fit(false);
    }

    internal static Size Available(int width, int height, double dpi) =>
        new(Math.Max(1, Math.Floor(width * 96d / dpi)), Math.Max(1, Math.Floor(height * 96d / dpi)));
}
