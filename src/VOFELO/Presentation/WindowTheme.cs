using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using Microsoft.Win32;
using Forms = System.Windows.Forms;
using Drawing = System.Drawing;
namespace VOFELO;
public static class WindowTheme
{
    [DllImport("dwmapi.dll")] private static extern int DwmSetWindowAttribute(IntPtr hwnd,int attribute,ref int value,int size);
    private static Forms.ContextMenuStrip? tray;
    private static string mode = "System";
    internal static void Start(Forms.ContextMenuStrip menu, string preference)
    {
        tray = menu;
        SetMode(preference);
        SystemEvents.UserPreferenceChanged += PreferenceChanged;
    }
    internal static void SetMode(string preference)
    {
        mode = preference;
        Refresh();
    }
    internal static void Stop()
    {
        SystemEvents.UserPreferenceChanged -= PreferenceChanged;
        tray = null;
    }
    private static void PreferenceChanged(object sender, UserPreferenceChangedEventArgs e) =>
        Application.Current?.Dispatcher.InvokeAsync(Refresh);

    private static bool SystemUsesDarkMode()
    {
        try
        {
            return Registry.GetValue(@"HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize",
                "AppsUseLightTheme", 1) is 0;
        }
        catch (Exception ex) when (ex is UnauthorizedAccessException or System.Security.SecurityException or System.IO.IOException) { return false; }
    }

    private static void Refresh()
    {
        bool dark = mode switch { "Dark" => true, "Light" => false, _ => SystemUsesDarkMode() };
        Palette.Update(dark, SystemParameters.HighContrast);
        foreach (Window window in Application.Current.Windows) Apply(window);
        if (tray == null) return;
        tray.Renderer = Palette.HighContrast ? new Forms.ToolStripSystemRenderer() :
            new Forms.ToolStripProfessionalRenderer(new MenuColors()) { RoundedEdges = false };
        tray.ForeColor = MenuColors.Ink;
        tray.BackColor = MenuColors.Surface;
        tray.Invalidate();
    }

    private sealed class MenuColors : Forms.ProfessionalColorTable
    {
        private static Drawing.Color Convert(System.Windows.Media.SolidColorBrush brush) =>
            Drawing.Color.FromArgb(brush.Color.R, brush.Color.G, brush.Color.B);
        public static Drawing.Color Ink => Convert(Palette.Text);
        public static Drawing.Color Surface => Convert(Palette.Card);
        public override Drawing.Color ToolStripDropDownBackground => Surface;
        public override Drawing.Color ImageMarginGradientBegin => Surface;
        public override Drawing.Color ImageMarginGradientMiddle => Surface;
        public override Drawing.Color ImageMarginGradientEnd => Surface;
        public override Drawing.Color MenuItemSelected => Convert(Palette.Selected);
        public override Drawing.Color MenuItemBorder => Convert(Palette.Accent);
        public override Drawing.Color MenuBorder => Convert(Palette.Line);
    }

    public static void Apply(Window window)
    {
        var handle=new WindowInteropHelper(window).Handle;
        if(handle==IntPtr.Zero)return;
        int enabled=Palette.Dark && !Palette.HighContrast ? 1 : 0;
        if(DwmSetWindowAttribute(handle,20,ref enabled,sizeof(int))!=0)
            DwmSetWindowAttribute(handle,19,ref enabled,sizeof(int));
    }
}
