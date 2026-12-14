using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using VOFELO;
using Brushes = System.Windows.Media.Brushes;
using Cursor = System.Windows.Forms.Cursor;
using ScreenPoint = System.Drawing.Point;
using Point = System.Windows.Point;

internal static class PluginDragCheck
{
    [DllImport("user32.dll")]
    private static extern void mouse_event(uint flags, uint dx, uint dy, uint data, UIntPtr extra);
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(ScreenPoint point);
    [DllImport("user32.dll")] private static extern IntPtr GetAncestor(IntPtr hwnd, uint flags);
    [DllImport("user32.dll")] private static extern bool ShowWindow(IntPtr hwnd, int command);

    internal static void Run()
    {
        var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
        app.Resources.MergedDictionaries.Add(new ResourceDictionary { Source = new Uri("/VOFELO;component/Assets/FluentIcons.xaml", UriKind.Relative) });
        var windowStyle = new Style(typeof(Window));
        windowStyle.Setters.Add(new Setter(Control.ForegroundProperty, Brushes.White));
        windowStyle.Setters.Add(new Setter(Control.BackgroundProperty, Brushes.Black));
        app.Resources.Add(typeof(Window), windowStyle);
        var textStyle = new Style(typeof(TextBlock));
        textStyle.Setters.Add(new Setter(TextBlock.ForegroundProperty, Brushes.White));
        app.Resources.Add(typeof(TextBlock), textStyle);
        app.Resources.Add("WarningButton", new Style(typeof(Button)));
        app.Resources.Add("PrimaryButton", new Style(typeof(Button)));
        app.Resources.Add("CompactDelayText", new DataTemplate());
        var temp = Directory.CreateTempSubdirectory();
        Storage.Root = temp.FullName;
        var catalog = new PluginCatalog();
        foreach (var name in new[] { "Alpha Translation", "Bravo Translation", "Charlie Translation" })
            catalog.Services.Add(new PluginInstance { Name = name, Kind = "translate" });
        catalog.Save();

        var initialPointer = Cursor.Position;
        Exception? failure = null;
        app.Dispatcher.InvokeAsync(new Action(async () =>
        {
            bool held = false;
            try
            {
                new MainWindow().OpenSettings();
                var window = app.Windows.OfType<Window>().Single(w => w.IsVisible);
                window.Left = SystemParameters.WorkArea.Left + 40;
                window.Top = SystemParameters.WorkArea.Top + 40;
                var hwnd = new WindowInteropHelper(window).Handle;
                ShowWindow(hwnd, 5);
                window.Topmost = true;
                window.Activate();
                var tabs = ((DockPanel)window.Content).Children.OfType<TabControl>().Single();
                tabs.SelectedItem = tabs.Items.OfType<TabItem>().Single(t => Equals(t.Tag, "外接服务"));
                window.UpdateLayout();
                await Task.Delay(250);
                var rows = Descendants(window).OfType<Border>().Where(b => b.Tag is PluginInstance).ToArray();
                var row = rows[0];
                var grab = ToScreen(row, 90, row.ActualHeight / 2);
                var empty = ToScreen(rows[^1], 90, rows[^1].ActualHeight + row.ActualHeight);
                var destination = ToScreen(rows[1], 90, 3); // Entire target row accepts a drop.
                var origin = ToScreen(row, 0, 0);
                var bottomRight = ToScreen(row, row.ActualWidth, row.ActualHeight);
                var size = new System.Drawing.Size(bottomRight.X - origin.X, bottomRight.Y - origin.Y);
                if (GetAncestor(WindowFromPoint(grab), 2) != hwnd || GetAncestor(WindowFromPoint(empty), 2) != hwnd)
                    throw new Exception("Interactive desktop does not show the test window at the drag coordinates.");
                using var before = Capture(origin, size);
                Cursor.Position = grab;
                await Task.Delay(100);
                mouse_event(2, 0, 0, 0, UIntPtr.Zero);
                held = true;
                await Task.Delay(80);
                Cursor.Position = new ScreenPoint(grab.X + 8, grab.Y + 8);
                await Task.Delay(100);
                Cursor.Position = empty;
                await Task.Delay(200);
                var pointer = Cursor.Position;
                var movedOrigin = new ScreenPoint(origin.X + pointer.X - grab.X, origin.Y + pointer.Y - grab.Y);
                if (pointer.Y < ToScreen(rows[^1], 0, rows[^1].ActualHeight).Y)
                    throw new Exception("The pointer did not reach the blank area below the list.");
                using var during = Capture(movedOrigin, size);
                CheckInk(before, during, 4, size.Width / 2);
                CheckInk(before, during, size.Width / 2, size.Width - 4);
                Cursor.Position = destination;
                await Task.Delay(100);
                mouse_event(4, 0, 0, 0, UIntPtr.Zero);
                held = false;
                await Task.Delay(300);
                var saved = PluginCatalog.Load().Services.Select(service => service.Name);
                if (!saved.SequenceEqual(new[] { "Bravo Translation", "Alpha Translation", "Charlie Translation" }))
                    throw new Exception("Dropping on the second row did not persist the swap.");
                Console.WriteLine("PASS: dragged row text and buttons visible below last row; drop persisted");
            }
            catch (Exception ex) { failure = ex; }
            finally
            {
                if (held) mouse_event(4, 0, 0, 0, UIntPtr.Zero);
                Cursor.Position = initialPointer;
                app.Shutdown();
            }
        }));
        try { app.Run(); }
        finally { temp.Delete(true); }
        if (failure != null) throw new InvalidOperationException("Plugin drag check failed", failure);
    }

    private static IEnumerable<DependencyObject> Descendants(DependencyObject root)
    {
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
        {
            var child = VisualTreeHelper.GetChild(root, i);
            yield return child;
            foreach (var nested in Descendants(child)) yield return nested;
        }
    }

    private static ScreenPoint ToScreen(FrameworkElement row, double x, double y)
    {
        var point = row.PointToScreen(new Point(x, y));
        return new ScreenPoint((int)Math.Round(point.X), (int)Math.Round(point.Y));
    }

    private static Bitmap Capture(ScreenPoint position, System.Drawing.Size size)
    {
        var bitmap = new Bitmap(size.Width, size.Height);
        using var graphics = Graphics.FromImage(bitmap);
        graphics.CopyFromScreen(position, ScreenPoint.Empty, size);
        return bitmap;
    }

    private static void CheckInk(Bitmap before, Bitmap during, int left, int right)
    {
        int ink = 0, visible = 0;
        for (int y = 3; y < before.Height - 3; y++)
        for (int x = left; x < right; x++)
        {
            if (before.GetPixel(x, y).G < 165) continue;
            ink++;
            // The mouse moves in physical pixels; a fractional WPF scale can shift glyphs by a pixel.
            if (Enumerable.Range(-1, 3).Any(dx => Enumerable.Range(-1, 3)
                .Any(dy => during.GetPixel(x + dx, y + dy).G >= 150))) visible++;
        }
        if (ink < 50 || visible < ink * 0.85)
            throw new Exception($"Drag did not paint the row at the pointer: {visible}/{ink} matching foreground pixels.");
    }
}
