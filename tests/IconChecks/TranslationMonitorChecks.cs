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
        var models = temp.CreateSubdirectory("plugins/ocr-models");
        System.IO.File.WriteAllText(System.IO.Path.Combine(models.FullName, "info.json"),
            """{"id":"plugin.ocr-models","plugin_type":"recognize","display":"Models","language":{"auto":"default","en":"english"}}""");
        System.IO.File.WriteAllText(System.IO.Path.Combine(models.FullName, "main.js"),
            "async function recognize(image, language) { return language; }");
        catalog.Services.Add(new PluginInstance { Name = "Models", Directory = models.Name, Kind = "recognize", LocalOnly = true });
        var preferences = new Settings();
        var window = new OcrWindow(() => preferences, catalog, _ => {})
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
            CheckOcrSelectors(window);
            var restored = Storage.Load();
            var reopened = new OcrWindow(() => restored, catalog, _ => {})
                { Opacity = 0, ShowActivated = false, ShowInTaskbar = false };
            try
            {
                PluginChecks.WaitForOcr(app.Dispatcher.Invoke(() => reopened.ShowImageAsync(decoded, screens[0]),
                    DispatcherPriority.Normal));
                if (reopened.CombinedResults() != "english")
                    throw new InvalidOperationException("Saved OCR service and model were not restored");
                Console.WriteLine("PASS reopened OCR uses saved plugin and model");
                void RecognizeAgain() => PluginChecks.WaitForOcr(app.Dispatcher.Invoke(
                    () => reopened.ShowImageAsync(decoded, screens[0]), DispatcherPriority.Normal));
                var script = System.IO.Path.Combine(models.FullName, "main.js");
                var good = System.IO.File.ReadAllText(script);
                foreach (var broken in new[] { "", "function recognize(", "function translate() {}",
                    "function recognize() {throw Error('missing dependency');}" })
                {
                    System.IO.File.WriteAllText(script, broken);
                    RecognizeAgain();
                    if (reopened.CombinedResults().Length < 40)
                        throw new InvalidOperationException("Did not fall back from broken OCR plugin");
                }
                var manifest = System.IO.Path.Combine(models.FullName, "info.json");
                var validManifest = System.IO.File.ReadAllText(manifest);
                System.IO.File.WriteAllText(manifest, "{");
                var first = catalog.Services[0];
                var originalDirectory = first.Directory;
                first.Directory = "absent";
                RecognizeAgain();
                if (reopened.CombinedResults() != "" || !Children(reopened).OfType<TextBlock>()
                    .Any(label => label.Text == UiText.Get("插件资源缺失或损坏")))
                    throw new InvalidOperationException("Expected a visible error when no OCR plugin is usable");
                first.Directory = originalDirectory;
                System.IO.File.WriteAllText(manifest, validManifest);
                System.IO.File.WriteAllText(script, good);
                RecognizeAgain();
                if (reopened.CombinedResults() != "english" || Storage.Load().OcrServiceKey != catalog.Services[1].Key)
                    throw new InvalidOperationException("Fallback overwrote OCR preferences");
                Console.WriteLine("PASS missing, corrupt, failing and restored OCR packages");
            }
            finally { reopened.Close(); }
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
                app.Resources.Add("LanguageComboBox", new Style(typeof(ComboBox)));
                app.Resources.Add("TranslationResultHeader", new ControlTemplate(typeof(Button)));
                CheckTargetChange(temp, restored);
                TranslationWindow OpenTranslation()
                {
                    var popup = new TranslationWindow(catalog, () => new Settings(), new SpeechPlayback())
                        { Opacity = 0, ShowActivated = false, ShowInTaskbar = false };
                    popup.Show();
                    Focus(popup);
                    return popup;
                }
                var recognized = window.CombinedResults();
                var translation = OpenTranslation();
                if (!window.IsVisible || window.Topmost || window.CombinedResults() != recognized)
                    throw new InvalidOperationException("Translation must preserve the unpinned OCR window and its results");
                Focus(window);
                if (!translation.IsVisible || translation.Topmost)
                    throw new InvalidOperationException("Returning to OCR dismissed or pinned translation");
                Focus(translation);
                Focus(window);
                if (!translation.IsVisible || !window.IsVisible || window.CombinedResults() != recognized)
                    throw new InvalidOperationException("Switching between popups lost a window or OCR results");
                Console.WriteLine("PASS both unpinned windows remain open when switching focus");
                window.Topmost = true;
                Focus(target);
                if (!window.IsVisible || translation.IsVisible)
                    throw new InvalidOperationException("Outside click should preserve only the pinned OCR window");
                window.Topmost = false;
                Focus(window);
                translation = OpenTranslation();
                window.SelectingImage = true;
                Focus(target);
                if (!window.IsVisible) throw new InvalidOperationException("Translation dismissed OCR during recapture");
                window.SelectingImage = false;
                Focus(window);
                translation = OpenTranslation();
                Focus(window);
                Focus(target);
                if (translation.IsVisible || window.IsVisible)
                    throw new InvalidOperationException("Outside click from OCR should dismiss both windows");
                window = new OcrWindow(() => new Settings(), catalog, _ => {})
                    { Opacity = 0, ShowActivated = false, ShowInTaskbar = false };
                window.Show();
                Focus(window);
                translation = OpenTranslation();
                translation.Topmost = true;
                Focus(target);
                if (window.IsVisible || !translation.IsVisible)
                    throw new InvalidOperationException("Outside click should preserve only the pinned translation window");
                translation.Topmost = false;
                window = new OcrWindow(() => new Settings(), catalog, _ => {})
                    { Opacity = 0, ShowActivated = false, ShowInTaskbar = false };
                window.Show();
                Focus(window);
                Focus(translation);
                if (!window.IsVisible) throw new InvalidOperationException("OCR closed before outside click");
                Focus(target);
                if (translation.IsVisible || window.IsVisible || app.Windows.OfType<OcrWindow>().Any())
                    throw new InvalidOperationException("Outside click should dismiss both unpinned windows");
                Console.WriteLine("PASS outside focus dismisses both popups and respects OCR pinning");
                Console.WriteLine("PASS OCR focus loss, pinned state and recapture");
            }
            finally { target.Close(); }
            CheckOcrEntryPoint(app);
        }
        finally { if (window.IsVisible) window.Close(); temp.Delete(true); }
    }

    private static System.Collections.Generic.IEnumerable<DependencyObject> Children(DependencyObject root)
    {
        foreach (var child in LogicalTreeHelper.GetChildren(root).OfType<DependencyObject>())
        {
            yield return child;
            foreach (var nested in Children(child)) yield return nested;
        }
    }

    private static void CheckTargetChange(System.IO.DirectoryInfo temp, Settings settings)
    {
        var folder = temp.CreateSubdirectory("plugins/target-test");
        System.IO.File.WriteAllText(System.IO.Path.Combine(folder.FullName, "info.json"),
            """{"id":"plugin.target-test","plugin_type":"translate","display":"Target"}""");
        System.IO.File.WriteAllText(System.IO.Path.Combine(folder.FullName, "main.js"),
            "async function translate(text, from, to) { return from + ':' + to + ':' + text; }");
        var catalog = new PluginCatalog();
        catalog.Services.Add(new PluginInstance { Name="Target", Directory=folder.Name, Kind="translate", LocalOnly=true });
        var popup = new TranslationWindow(catalog, () => settings, new SpeechPlayback());
        try
        {
            var input = Children(popup).OfType<TextBox>().Single();
            var target = Children(popup).OfType<ComboBox>().Single(box => Equals(box.SelectedValue, "zh_cn"));
            var ready = new System.Threading.Tasks.TaskCompletionSource();
            popup.Dispatcher.Invoke(() =>
            {
                input.Text = "sample";
                target.SelectedValue = "en";
                target.SelectedValue = "ja";
                var result = Children(popup).OfType<TextBox>().Single(box => box.IsReadOnly);
                result.TextChanged += (_, _) => ready.TrySetResult();
            }, DispatcherPriority.Normal);
            PluginChecks.WaitForOcr(ready.Task);
            if (Children(popup).OfType<TextBox>().Single(box => box.IsReadOnly).Text != "auto:ja:sample" ||
                Storage.Load().TranslationTarget != "ja")
                throw new InvalidOperationException("Target change did not translate and persist the latest language");
            Console.WriteLine("PASS target change translates existing text with latest language");
        }
        finally { popup.Close(); }
    }

    private static void CheckOcrSelectors(OcrWindow window)
    {
        var controls = Children(window).OfType<Control>().ToArray();
        var plugin = controls.OfType<ComboBox>().Single(box => box.SelectedItem is PluginInstance);
        var model = controls.OfType<ComboBox>().Single(box => box.SelectedItem is ComboBoxItem);
        var retry = controls.OfType<Button>().Single(button => Equals(button.ToolTip, UiText.Get("重新识别")));
        var actions = (StackPanel)retry.Parent;
        if (actions.HorizontalAlignment != HorizontalAlignment.Right ||
            !actions.Children.OfType<Button>().Select(button => button.ToolTip).SequenceEqual(
                new[] { UiText.Get("重新识别"), UiText.Get("复制文本"), UiText.Get("翻译") }))
            throw new InvalidOperationException("Unexpected OCR action layout");

        void ExpectResult(string expected)
        {
            if (!model.IsEnabled || !plugin.IsEnabled || retry.IsEnabled || window.CombinedResults() != "")
                throw new InvalidOperationException("OCR did not clear the old text and start a new request");
            var ready = new System.Threading.Tasks.TaskCompletionSource();
            void Changed(object sender, DependencyPropertyChangedEventArgs e)
            {
                if (retry.IsEnabled) ready.TrySetResult();
            }
            retry.IsEnabledChanged += Changed;
            try { PluginChecks.WaitForOcr(ready.Task); }
            finally { retry.IsEnabledChanged -= Changed; }
            if (window.CombinedResults() != expected)
                throw new InvalidOperationException($"Expected OCR result {expected}, got {window.CombinedResults()}");
        }
        // Match real input events so async recognition resumes on the WPF dispatcher.
        void Select(ComboBox box, int index) =>
            window.Dispatcher.Invoke(() => { box.SelectedIndex = index; }, DispatcherPriority.Normal);
        Select(plugin, 1);
        ExpectResult("default");
        Select(model, 1);
        ExpectResult("english");
        Select(plugin, 0);
        Select(plugin, 1);
        ExpectResult("english");
        Select(model, 0);
        Select(plugin, 0);
        Select(plugin, 1);
        Select(model, 1);
        ExpectResult("english");
        Console.WriteLine("PASS OCR plugin and model changes rerun recognition, latest selection wins");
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
        var result = new TextBox { IsReadOnly = true, Text = "Translation" };
        var content = new Border { Height = 1200, Child = result };
        var viewer = new TranslationWindow.ResultsViewer { Content = content };
        var window = new Window
        {
            Width = 410, Height = 400, WindowStyle = WindowStyle.None, Opacity = 0,
            ShowActivated = false, ShowInTaskbar = false, Content = viewer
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
                placement.Move(new System.Drawing.Rectangle(area.Right - 100, area.Top + 10, 30, 20));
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
            foreach (bool nearBottom in new[] { false, true })
            {
                var area = screen.WorkingArea;
                var selection = new System.Drawing.Rectangle(area.Left + area.Width / 3,
                    nearBottom ? area.Bottom - 40 : area.Top + area.Height / 2, 120, 20);
                placement.Move(selection);
                var initial = ReadBounds();
                content.Height = 1200;
                var expanded = ReadBounds();
                if (nearBottom)
                {
                    result.RaiseEvent(new System.Windows.Input.MouseWheelEventArgs(
                        System.Windows.Input.Mouse.PrimaryDevice, Environment.TickCount, -120)
                        { RoutedEvent = System.Windows.Input.Mouse.PreviewMouseWheelEvent });
                    if (ReadBounds() != expanded || viewer.VerticalOffset <= 0)
                        throw new InvalidOperationException("Wheel over translation text did not scroll results in place");
                }
                content.Height = 250;
                var collapsed = ReadBounds();
                bool above = initial.Bottom <= selection.Top && initial.Left < selection.Right && initial.Right > selection.Left;
                if (nearBottom)
                {
                    var dpi = CaptureWindow.GetDpi(screen);
                    var available = WindowLayout.Available(area.Width, area.Height, dpi);
                    double reserved = TranslationPlacement.AutoSize(available, 600).Height * dpi / 96;
                    if (!above || Math.Abs(initial.Height - reserved) > 1)
                        throw new InvalidOperationException($"Missing reserved space or scrolling above selection: {initial}");
                }
                bool stable = above ? expanded == initial : expanded.Location == initial.Location;
                if (!stable || !area.Contains(expanded) || collapsed != initial)
                    throw new InvalidOperationException($"Translation moved on result expansion or collapse: {initial} -> {expanded} -> {collapsed}");
                Console.WriteLine($"PASS stable translation on {screen.DeviceName}: {initial} -> {expanded}");
            }
            var ocr = new Window { WindowStyle = WindowStyle.None, Opacity = 0,
                ShowActivated = false, ShowInTaskbar = false };
            ocr.Show();
            try
            {
                var owner = new WindowInteropHelper(ocr).Handle;
                foreach (var screen in screens)
                foreach (bool nearRight in new[] { false, true })
                {
                    var area = screen.WorkingArea;
                    int gap = (int)Math.Ceiling(8 * CaptureWindow.GetDpi(screen) / 96d);
                    int width = area.Width / 3;
                    int x = nearRight ? area.Right - width - 10 : area.Left + 10;
                    int top = area.Top + area.Height / 5;
                    SetWindowPos(owner, IntPtr.Zero, x, top, width, area.Height / 2, 0x0014);
                    ReadBounds();
                    var rect = new int[4];
                    if (!GetWindowRect(owner, rect)) throw new InvalidOperationException("No OCR bounds");
                    placement.Move(new System.Drawing.Rectangle(0, 0, 1, 1), ocr);
                    var initial = ReadBounds();
                    content.Height = 1200;
                    var expanded = ReadBounds();
                    content.Height = 250;
                    if (initial.Top != rect[1] || expanded.Location != initial.Location || !area.Contains(expanded) ||
                        (nearRight ? initial.Right != rect[0] - gap : initial.Left != rect[2] + gap))
                        throw new InvalidOperationException($"Unexpected OCR translation placement: {initial} -> {expanded}");
                    Console.WriteLine($"PASS aligned OCR translation on {screen.DeviceName}: {initial}");
                }
            }
            finally { ocr.Close(); }
        }
        finally { window.Close(); }
    }
}
