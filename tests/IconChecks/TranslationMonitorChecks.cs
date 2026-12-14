using System;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Threading;
using VOFELO;
using Forms = System.Windows.Forms;

internal static class TranslationMonitorChecks
{
    [DllImport("user32.dll")]
    private static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(IntPtr hwnd, [Out] int[] bounds);
    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int width, int height, uint flags);

    internal static void CheckOcr()
    {
        SetThreadDpiAwarenessContext(new IntPtr(-4));
        var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
        app.Resources.MergedDictionaries.Add(new ResourceDictionary {
            Source = new Uri("/VOFELO;component/Assets/FluentIcons.xaml", UriKind.Relative) });
        var temp = System.IO.Directory.CreateTempSubdirectory();
        Storage.Root = temp.FullName;
        var folder = temp.CreateSubdirectory("plugins/ocr-test");
        System.IO.File.WriteAllText(System.IO.Path.Combine(folder.FullName, "info.json"),
            """{"id":"plugin.ocr-test","plugin_type":"recognize","display":"Test"}""");
        System.IO.File.WriteAllText(System.IO.Path.Combine(folder.FullName, "main.js"),
            "async function recognize(image) { return image; }");
        var catalog = new PluginCatalog();
        catalog.Services.Add(new PluginInstance { Name = "Test", Directory = folder.Name, Kind = "recognize", LocalOnly = true });
        var window = new OcrWindow(() => new Settings(), catalog, _ => {})
            { Opacity = 0, ShowActivated = false, ShowInTaskbar = false };
        try
        {
            var screens = Forms.Screen.AllScreens;
            var tasks = new System.Collections.Generic.List<System.Threading.Tasks.Task>();
            foreach (var screen in screens.Reverse().Concat(screens).Append(screens[0]))
            {
                var bitmap = System.Windows.Media.Imaging.BitmapSource.Create(1 + tasks.Count, 1, 96, 96,
                    System.Windows.Media.PixelFormats.Bgra32, null, new byte[64], 64);
                app.Dispatcher.Invoke(() => { tasks.Add(window.ShowImageAsync(bitmap, screen)); }, DispatcherPriority.Normal);
                app.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
                var bounds = new int[4];
                if (!GetWindowRect(new WindowInteropHelper(window).Handle, bounds)) throw new InvalidOperationException();
                var area = screen.WorkingArea;
                var actual = System.Drawing.Rectangle.FromLTRB(bounds[0], bounds[1], bounds[2], bounds[3]);
                var dpi = CaptureWindow.GetDpi(screen);
                Console.WriteLine($"OCR {screen.DeviceName} {dpi} DPI {actual}");
                if (app.Windows.OfType<OcrWindow>().Count() != 1 || !area.Contains(actual) ||
                    Math.Abs(actual.Width - Math.Min(area.Width, 800 * dpi / 96d)) > 1 ||
                    Math.Abs(actual.Height - Math.Min(area.Height, 420 * dpi / 96d)) > 1 ||
                    Math.Abs(actual.Left + actual.Right - area.Left - area.Right) > 2 ||
                    Math.Abs(actual.Top + actual.Bottom - area.Top - area.Bottom) > 2)
                    throw new InvalidOperationException("OCR not centered on the target screen");
            }
            PluginChecks.WaitForOcr(System.Threading.Tasks.Task.WhenAll(tasks));
            using var stream = new System.IO.MemoryStream(Convert.FromBase64String(window.CombinedResults()));
            var decoded = System.Windows.Media.Imaging.BitmapFrame.Create(stream);
            if (decoded.PixelWidth != tasks.Count) throw new InvalidOperationException("Stale OCR result");
            Console.WriteLine("PASS latest image wins");
            var target = new Window { Width = 200, Height = 100, Opacity = 0, ShowInTaskbar = false, ShowActivated = false };
            try
            {
                WindowLayout.CenterOn(target, screens.Last());
                target.Show();
                void Focus(Window next)
                {
                    next.Activate();
                    app.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
                    if (!next.IsActive) throw new InvalidOperationException("Test window did not receive focus");
                }
                window.Topmost = true;
                Focus(window);
                Focus(target);
                if (!window.IsVisible) throw new InvalidOperationException("Pinned OCR dismissed");
                Focus(window);
                window.Topmost = false;
                window.SelectingImage = true;
                Focus(target);
                if (!window.IsVisible) throw new InvalidOperationException("OCR dismissed during recapture");
                window.SelectingImage = false;
                Focus(window);
                Focus(target);
                if (window.IsVisible || app.Windows.OfType<OcrWindow>().Any())
                    throw new InvalidOperationException("Inactive OCR window remained open");
                Console.WriteLine("PASS OCR focus loss, pinned state and recapture");
            }
            finally { target.Close(); }
            CheckOcrEntryPoint(app);
        }
        finally { if (window.IsVisible) window.Close(); temp.Delete(true); }
    }

    private static void CheckOcrEntryPoint(Application app)
    {
        // Exercise the same callback used by capture, history and the annotation editor.
        // The empty temporary catalog keeps this check independent of installed services.
        var style = new Style(typeof(Window));
        style.Setters.Add(new Setter(UIElement.OpacityProperty, 0d));
        style.Setters.Add(new Setter(Window.ShowActivatedProperty, false));
        style.Setters.Add(new Setter(Window.ShowInTaskbarProperty, false));
        app.Resources.Add(typeof(Window), style);
        var main = new MainWindow();
        OcrWindow Capture(int width)
        {
            var image = System.Windows.Media.Imaging.BitmapSource.Create(width, 1, 96, 96,
                System.Windows.Media.PixelFormats.Bgra32, null, new byte[width * 4], width * 4);
            var expected = Forms.Screen.FromPoint(CaptureWindow.PhysicalCursorPosition);
            main.Recognize(image);
            app.Dispatcher.Invoke(() => {}, DispatcherPriority.ApplicationIdle);
            var current = app.Windows.OfType<OcrWindow>().Single();
            var handle = new WindowInteropHelper(current).Handle;
            if (!current.IsVisible || Forms.Screen.FromHandle(handle).DeviceName != expected.DeviceName)
                throw new InvalidOperationException("OCR did not open on the cursor monitor");
            if (!ContainsPreview(current, image))
                throw new InvalidOperationException("OCR preview did not replace the previous bitmap");
            return current;
        }
        static bool ContainsPreview(DependencyObject element, System.Windows.Media.ImageSource image)
        {
            if (element is Image preview && ReferenceEquals(preview.Source, image)) return true;
            for (int i = 0; i < System.Windows.Media.VisualTreeHelper.GetChildrenCount(element); i++)
                if (ContainsPreview(System.Windows.Media.VisualTreeHelper.GetChild(element, i), image)) return true;
            return false;
        }
        try
        {
            var original = Capture(3);
            original.Topmost = true;
            if (Capture(7) != original || !original.Topmost)
                throw new InvalidOperationException("Repeated OCR must reuse the pinned window");
            original.Close();
            if (Capture(11) == original)
                throw new InvalidOperationException("A closed OCR window was reused");
            Console.WriteLine("PASS OCR entry point uses cursor monitor, replaces preview, preserves pin and reopens after close");
        }
        finally
        {
            foreach (var active in app.Windows.OfType<OcrWindow>().ToArray()) active.Close();
            app.Resources.Remove(typeof(Window));
        }
    }

    internal static void Run()
    {
        SetThreadDpiAwarenessContext(new IntPtr(-4));
        var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
        var screens = Forms.Screen.AllScreens;
        var content = new Border { Height = 1200 };
        var window = new Window
        {
            Width = 410, Height = 400, WindowStyle = WindowStyle.None, Opacity = 0,
            ShowActivated = false, ShowInTaskbar = false, Content = new ScrollViewer { Content = content }
        };
        var placement = new TranslationPlacement(window, content);
        var handle = new WindowInteropHelper(window).EnsureHandle();
        window.Show();
        System.Drawing.Rectangle ReadBounds()
        {
            app.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
            var bounds = new int[4];
            if (!GetWindowRect(handle, bounds)) throw new InvalidOperationException("No window bounds");
            return System.Drawing.Rectangle.FromLTRB(bounds[0], bounds[1], bounds[2], bounds[3]);
        }
        void Check(Forms.Screen screen)
        {
            var actual = ReadBounds();
            var area = screen.WorkingArea;
            var dpi = CaptureWindow.GetDpi(screen);
            var size = TranslationPlacement.AutoSize(WindowLayout.Available(area.Width, area.Height, dpi), content.Height + 16);
            Console.WriteLine($"{screen.DeviceName} {dpi} DPI {actual}");
            if (!area.Contains(actual) || Math.Abs(actual.Width - size.Width * dpi / 96) > 1 ||
                Math.Abs(actual.Height - size.Height * dpi / 96) > 1)
                throw new InvalidOperationException("Unexpected window bounds after monitor change");
        }
        try
        {
            ReadBounds(); // Finish the initial layout before testing full-height placement.
            foreach (var screen in screens.Append(screens[0]))
            {
                var area = screen.WorkingArea;
                placement.Move(new System.Drawing.Rectangle(area.Right - 100, area.Bottom - 100, 30, 20));
                Check(screen);
            }
            foreach (var screen in screens.Skip(1).Append(screens[0]))
            {
                var area = screen.WorkingArea;
                SetWindowPos(handle, IntPtr.Zero, area.Left + 20, area.Top + 20, 0, 0, 0x0015);
                Check(screen);
            }
            content.Height = 250;
            Check(screens[0]);
            foreach (var screen in screens)
            {
                var area = screen.WorkingArea;
                placement.Move(new System.Drawing.Rectangle(area.Left + area.Width / 3, area.Top + area.Height / 2, 120, 20));
                var initial = ReadBounds();
                content.Height = 1200;
                var expanded = ReadBounds();
                content.Height = 250;
                var collapsed = ReadBounds();
                if (expanded.Location != initial.Location || !area.Contains(expanded) || collapsed != initial)
                    throw new InvalidOperationException($"Translation moved on result expansion or collapse: {initial} -> {expanded} -> {collapsed}");
                Console.WriteLine($"PASS stable translation on {screen.DeviceName}: {initial} -> {expanded}");
            }
        }
        finally { window.Close(); }
    }
}
