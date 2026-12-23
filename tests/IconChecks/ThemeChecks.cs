using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using VOFELO;

internal static class ThemeChecks
{
    internal static void Run()
    {
        // Only load resources. Pumping the dispatcher would run the single-instance startup code.
        var app = new App();
        app.InitializeComponent();
        var temp = Directory.CreateTempSubdirectory("vofelo-theme-");
        var previous = Storage.Root;
        Storage.Root = temp.FullName;
        try { CheckResources(app); }
        finally { Storage.Root = previous; temp.Delete(true); }
    }

    private static void CheckResources(App app)
    {
        var panel = new StackPanel();
        var input = new TextBox { Text = "翻译 Translation" };
        var primary = new Button { Content = "保存", Style = (Style)app.FindResource("PrimaryButton") };
        var card = new Border { Background = Palette.Card, Child = input };
        panel.Children.Add(card);
        panel.Children.Add(primary);
        panel.Measure(new Size(360, 240));
        panel.Arrange(new Rect(0, 0, 360, 240));
        foreach (bool dark in new[] { true, false, true })
        {
            Palette.Update(dark, false);
            Check(card.Background, dark ? 0x27272A : 0xFFFFFF);
            Check(input.Foreground, dark ? 0xF4F4F5 : 0x18181B);
            Check(input.Background, dark ? 0x323236 : 0xFAFAFA);
            Check(primary.Background, dark ? 0x43C8DF : 0x007588);
            if (input.Template.FindName("PART_ContentHost", input) is not ScrollViewer)
                throw new InvalidOperationException("Missing text editor host");
        }
        Palette.Update(false, true);
        if (Palette.Card.Color != SystemColors.WindowColor || Palette.Text.Color != SystemColors.WindowTextColor)
            throw new InvalidOperationException("High contrast palette mismatch");
        foreach (var (width, height) in new[] { (1920,1080), (2560,1440), (3840,2160) })
        foreach (int dpi in new[] { 96,120,144,192,288 })
        {
            var size = WindowLayout.Available(width, height - 48, dpi);
            if (size.Width != width * 96 / dpi || size.Height != (height - 48) * 96 / dpi)
                throw new InvalidOperationException("Work area conversion failed");
        }
        var primaryArea = WindowLayout.Available(1920, 1152, 96);
        var secondaryArea = WindowLayout.Available(3840, 2016, 288);
        var compact = TranslationPlacement.InitialSize(secondaryArea);
        if (compact != new Size(410, 470) || TranslationPlacement.InitialSize(primaryArea) != new Size(410, 700) ||
            TranslationPlacement.InitialSize(new Size(800, 500)) != new Size(280, 350))
            throw new InvalidOperationException("Unexpected default translation size");
        foreach (int left in new[] { -3840, 1920 })
        {
            var area = new System.Drawing.Rectangle(left, -160, 3840, 2016);
            var selection = new System.Drawing.Rectangle(area.Right - 100, area.Bottom - 30, 80, 20);
            var bounds = TranslationPlacement.Place(area, selection, 1230, 1410, 3);
            if (!area.Contains(bounds) || bounds.IntersectsWith(selection))
                throw new InvalidOperationException("Translation placement escaped the destination or covered the selection");
        }
        CheckTranslationPlacement();
        CheckPendingTranslation();
        var main = new MainWindow();
        Render(main.CreateSettingsWindow(), "settings", 864, 580);
        CheckPluginDialog();
        CheckAppearance();
        CheckShortcutReset();

        Render(new TranslationWindow(new PluginCatalog(), () => new Settings(), new SpeechPlayback()), "translation", (int)compact.Width, (int)compact.Height);
        Render(new OcrWindow(() => new Settings(), new PluginCatalog(), _ => { }), "ocr", 630, 310);
        Console.WriteLine("Theme and DPI checks passed");
    }

    private static void CheckTranslationPlacement()
    {
        var secondary = new System.Drawing.Rectangle(-1920, -240, 1920, 2160);
        var edge = new System.Drawing.Rectangle(-100, 828, 80, 30);
        var below = TranslationPlacement.Place(secondary, edge, 615, 1050, 1.5);
        if (below != new System.Drawing.Rectangle(-615, 870, 615, 1050))
            throw new InvalidOperationException("Default window should fit exactly below selection");
        edge.Y++;
        var above = TranslationPlacement.Place(secondary, edge, 615, 1050, 1.5);
        if (above != new System.Drawing.Rectangle(-615, -233, 615, 1050))
            throw new InvalidOperationException("Moving above selection must preserve default size");
        var beside = TranslationPlacement.PlaceBeside(secondary, edge, 615, 1050, 1.5);
        if (beside.Size != below.Size || !secondary.Contains(beside))
            throw new InvalidOperationException("OCR translation must keep its default size");
    }

    private static void CheckPendingTranslation()
    {
        var folder = Directory.CreateDirectory(Path.Combine(Storage.Root, "plugins", "pending"));
        File.WriteAllText(Path.Combine(folder.FullName, "main.js"), "function translate(text) { return text; }");
        File.WriteAllText(Path.Combine(folder.FullName, "info.json"),
            """{"id":"plugin.pending","display":"Pending","plugin_type":"translate"}""");
        var catalog = new PluginCatalog();
        for (int i = 0; i < 2; i++)
            catalog.Services.Add(new PluginInstance { Name = "test", Kind = "translate", Directory = folder.Name });
        var window = new TranslationWindow(catalog, () => new Settings(), new SpeechPlayback());
        var root = (DockPanel)window.Content;
        var top = (StackPanel)root.Children[0];
        var source = (TextBox)((StackPanel)((Border)top.Children[1]).Child).Children[0];
        var cards = (StackPanel)root.Children.OfType<TranslationWindow.ResultsViewer>().Single().Content;
        var status = root.Children.OfType<TextBlock>().First();
        source.Text = "test";
        var pending = new TaskCompletionSource<string>();
        CancellationToken active = default;
        var task = window.TranslateWith((_, token) => { active = token; return pending.Task; });
        if (!window.IsTranslating || cards.Children.Count != 2)
            throw new InvalidOperationException("Expected two pending translation cards");
        var first = cards.Children[0];
        window.ShowForText("", default);
        window.ShowForText("test", default);
        if (source.Text != "test" || active.IsCancellationRequested || cards.Children[0] != first || window.IsVisible)
            throw new InvalidOperationException("Repeated shortcut replaced a pending translation");
        source.Text = "  ";
        if (window.IsTranslating || !active.IsCancellationRequested || cards.Children.Count != 0 || status.Text != "")
            throw new InvalidOperationException("Empty input left a pending translation");
        pending.SetResult("\"late\"");
        task.GetAwaiter().GetResult();
        int calls = 0;
        Task<string> Invoke(PluginInstance plugin, CancellationToken token) =>
            ++calls == 1 ? throw new OperationCanceledException() : Task.FromResult("\"done\"");
        window.TranslateWith(Invoke).GetAwaiter().GetResult();
        if (calls != 0 || cards.Children.Count != 0 || status.Text != "")
            throw new InvalidOperationException("Blank input dispatched a plugin or restored stale results");
        source.Text = "next";
        window.TranslateWith(Invoke).GetAwaiter().GetResult();
        var texts = cards.Children.Cast<Border>().Select(card => (DockPanel)card.Child)
            .Select(panel => (StackPanel)((StackPanel)panel.Children[1]).Children[0])
            .Select(body => ((TextBox)body.Children[0]).Text);
        if (window.IsTranslating || !texts.SequenceEqual(new[] { UiText.Get("翻译超时"), "done" }))
            throw new InvalidOperationException("Timeout left a plugin pending or blocked the next plugin");
        Console.WriteLine("PASS repeated shortcut, empty input, late result and plugin timeout");
    }

    private static void CheckAppearance()
    {
        Directory.CreateDirectory(Storage.Root);
        File.WriteAllText(Path.Combine(Storage.Root, "settings.json"), """{"CaptureHotkey":"Ctrl+F8"}""");
        var window = new MainWindow().CreateSettingsWindow();
        var tabs = ((DockPanel)window.Content).Children.OfType<TabControl>().Single();
        var general = tabs.Items.OfType<TabItem>().Single(tab => Equals(tab.Tag, "常规设置"));
        tabs.SelectedItem = general;
        var page = (StackPanel)((ScrollViewer)general.Content).Content;
        var appearance = (StackPanel)page.Children.OfType<Border>().First().Child;
        var pickers = appearance.Children.OfType<DockPanel>().SelectMany(row => row.Children.OfType<ComboBox>());
        var language = pickers.Single(box => System.Windows.Automation.AutomationProperties.GetName(box) == "软件语言");
        if (language.Items.Count != 9 || !Equals(language.SelectedValue, "zh-CN"))
            throw new InvalidOperationException("Expected nine UI languages and Simplified Chinese by default");
        var picker = pickers.Single(box => System.Windows.Automation.AutomationProperties.GetName(box) == "主题模式");
        if (!Equals(picker.SelectedValue, "System"))
            throw new InvalidOperationException("Existing profiles must follow the system by default");
        foreach (string mode in new[] { "Light", "Dark", "System" })
        {
            picker.SelectedValue = mode;
            var saved = Storage.Load();
            if (saved.ThemeMode != mode || saved.CaptureHotkey != "Ctrl+F8" ||
                (mode != "System" && Palette.Dark != (mode == "Dark")))
                throw new InvalidOperationException($"Theme selection failed: {mode}");
        }
        Render(window, "appearance", 864, 580);
        foreach (ComboBoxItem option in language.Items)
        {
            var code = (string)option.Tag;
            UiText.Language = code;
            var localized = new MainWindow(new Settings { UiLanguage = code }).CreateSettingsWindow(2);
            var navigation = ((DockPanel)localized.Content).Children.OfType<TabControl>().Single();
            var selected = (TabItem)navigation.SelectedItem;
            var body = (StackPanel)((ScrollViewer)selected.Content).Content;
            var section = (StackPanel)body.Children.OfType<Border>().First().Child;
            var selector = section.Children.OfType<DockPanel>().SelectMany(row => row.Children.OfType<ComboBox>())
                .Single(box => System.Windows.Automation.AutomationProperties.GetName(box) == UiText.Get("软件语言"));
            if (!Equals(selector.SelectedValue, code) || (localized.FlowDirection == FlowDirection.RightToLeft) != (code == "ar"))
                throw new InvalidOperationException($"Incorrect settings language or direction for {code}");
            Render(localized, $"settings-{code}", 864, 580);
            CheckLocalizedLayout(code);
        }
        UiText.Language = "zh-CN";
    }

    private static void CheckLocalizedLayout(string code)
    {
        var settings = new Settings { UiLanguage = code, CaptureHotkey = "Ctrl+F8" };
        foreach (int index in new[] { 0, 1, 2, 3 })
        {
            var window = new MainWindow(settings).CreateSettingsWindow(index);
            Inspect(window, $"tab-{index}", 804, 440);
        }
        var page = new PluginServicesPage(new PluginCatalog(), () => settings);
        Inspect(page.CreatePluginDialog(new PluginInstance { Name = "Example", Directory = "form-test", Kind = "collection" }),
            "plugin", 540, 440);
        Inspect(new TranslationWindow(new PluginCatalog(), () => settings, new SpeechPlayback()), "translate", 360, 360);
        Inspect(new OcrWindow(() => settings, new PluginCatalog(), _ => { }), "ocr", 630, 310);

        void Inspect(Window window, string name, int width, int height)
        {
            var content = (UIElement)window.Content;
            window.Content = null;
            var host = new Border { Child = content, FlowDirection = window.FlowDirection };
            TextBlock.SetFontFamily(host, window.FontFamily);
            TextBlock.SetFontSize(host, window.FontSize);
            void Layout()
            {
                host.Measure(new Size(width, height));
                host.Arrange(new Rect(0, 0, width, height));
                host.UpdateLayout();
            }
            Layout();
            CheckLabels(host, name);
            if (window is TranslationWindow)
            {
                var selectors = Descendants(host).OfType<ComboBox>().ToArray();
                var source = selectors.Single(box => box.Items.Count == 36);
                var target = selectors.Single(box => box.Items.Count == 35);
                var names = target.Items.Cast<System.Collections.Generic.KeyValuePair<string,string>>()
                    .ToDictionary(pair => pair.Key, pair => pair.Value);
                if (!Equals(source.SelectedValue, "auto") || names["en"] != "English" ||
                    names["zh_tw"] != "繁體中文" || names["ja"] != "日本語" ||
                    !source.Items.Cast<object>().Skip(1).SequenceEqual(target.Items.Cast<object>()))
                    throw new InvalidOperationException($"Incorrect translation language list for {code}");
                if (name == "reopened")
                {
                    if (!Equals(target.SelectedValue, "pt_br"))
                        throw new InvalidOperationException("Translation target was not restored");
                    return;
                }
                if (!Equals(target.SelectedValue, "zh_cn"))
                    throw new InvalidOperationException("Unexpected default translation target");
                for (int i = 0; i < selectors.Max(box => box.Items.Count); i++)
                {
                    foreach (var box in selectors) box.SelectedIndex = i % box.Items.Count;
                    Layout();
                    CheckLabels(host, name);
                }
                target.SelectedValue = "pt_br";
                source.SelectedValue = "ja";
                var saved = Storage.Load();
                if (saved.TranslationTarget != "pt_br" || saved.UiLanguage != code || saved.CaptureHotkey != "Ctrl+F8")
                    throw new InvalidOperationException("Changing target must preserve app language and shortcuts");
                Inspect(new TranslationWindow(new PluginCatalog(), () => saved, new SpeechPlayback()), "reopened", 360, 360);
            }
        }

        void CheckLabels(Border host, string name)
        {
            foreach (var label in Descendants(host).OfType<TextBlock>())
            {
                if (string.IsNullOrWhiteSpace(label.Text)) continue;
                var bounds = new Rect(label.RenderSize);
                for (Visual? node = label; node != null; node = VisualTreeHelper.GetParent(node) as Visual)
                {
                    // Content below the fold is reachable by scrolling.
                    if (node is ScrollContentPresenter) break;
                    var clip = VisualTreeHelper.GetClip(node);
                    if (clip == null && node != host) continue;
                    var rect = clip?.Bounds ?? new Rect(host.RenderSize);
                    rect.Inflate(1, 1);
                    var area = label.TransformToVisual(node).TransformBounds(bounds);
                    if (rect.Contains(area)) continue;
                    throw new InvalidOperationException(
                        $"Clipped {code} {name} label '{label.Text}' in {node.GetType().Name}: {area} vs {rect}");
                }
            }
        }

        static System.Collections.Generic.IEnumerable<DependencyObject> Descendants(DependencyObject parent)
        {
            for (int i = 0; i < VisualTreeHelper.GetChildrenCount(parent); i++)
            {
                var child = VisualTreeHelper.GetChild(parent, i);
                if (child is UIElement { Visibility: not Visibility.Visible }) continue;
                yield return child;
                foreach (var nested in Descendants(child)) yield return nested;
            }
        }
    }

    private static void CheckShortcutReset()
    {
        var settings = new Settings { DelayedCaptureSeconds = 10 };
        settings.ShortcutEnabled["选中文字翻译"] = false;
        settings.ShortcutEnabled["截图 OCR"] = false;
        var main = new MainWindow(settings);
        var window = main.CreateSettingsWindow();
        var tabs = ((DockPanel)window.Content).Children.OfType<TabControl>().Single();
        var tab = tabs.Items.OfType<TabItem>().Single(item => Equals(item.Tag, "快捷键"));
        var page = (StackPanel)((ScrollViewer)tab.Content).Content;
        var section = (StackPanel)page.Children.OfType<Border>().First().Child;
        var controls = section.Children.OfType<DockPanel>().SelectMany(row => row.Children.Cast<UIElement>()).ToArray();
        var toggles = controls.OfType<CheckBox>().ToArray();
        var keys = controls.OfType<TextBox>().ToArray();
        var delay = controls.OfType<ComboBox>().Single();
        var reset = controls.OfType<StackPanel>().Single().Children.OfType<Button>()
            .Single(button => System.Windows.Automation.AutomationProperties.GetName(button) == "恢复默认");
        foreach (var key in keys) key.Text = "Ctrl+F8";
        toggles[0].IsChecked = false;
        toggles[2].IsChecked = true;
        reset.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        if (!toggles.Select(toggle => toggle.IsChecked).SequenceEqual(new bool?[] { false, false, true, true }) ||
            !keys.Select(key => key.Text).SequenceEqual(new[] { "Ctrl+D1", "Ctrl+D2", "Ctrl+D3", "Ctrl+D4" }) ||
            !Equals(delay.SelectedItem, "3 秒"))
            throw new InvalidOperationException("Shortcut reset must restore keys and delay while preserving current toggles");
        Console.WriteLine("PASS shortcut reset preserves current toggles");
        tabs.SelectedItem = tab;
        window.Show();
        try
        {
            window.Activate();
            window.UpdateLayout();
            int calls = 0;
            if (!keys[2].Focus()) throw new InvalidOperationException("Cannot focus shortcut editor");
            main.DispatchShortcut(settings.CaptureHotkey, () => calls++);
            if (calls != 0 || keys[2].Text != settings.CaptureHotkey)
                throw new InvalidOperationException("Registered shortcut must be recorded without executing");
            if (!toggles[2].Focus()) throw new InvalidOperationException("Cannot leave shortcut editor");
            main.DispatchShortcut(settings.CaptureHotkey, () => calls++);
            if (calls != 1) throw new InvalidOperationException("Shortcut must execute outside the editor");
            Console.WriteLine("PASS duplicate shortcut recording and normal dispatch");
        }
        finally { window.Close(); }
    }

    private static void CheckPluginDialog()
    {
        var folder = Directory.CreateDirectory(Path.Combine(Storage.Root, "plugins", "form-test"));
        File.WriteAllText(Path.Combine(folder.FullName, "main.js"), "");
        File.WriteAllText(Path.Combine(folder.FullName, "info.json"), """
            {"id":"plugin.form-test","display":"示例服务","plugin_type":"collection","needs":[
              {"key":"endpoint","display":"自定义服务接口地址","default":"https://example.org/translation/v1"},
              {"key":"token","display":"访问令牌","default":"example"},
              {"key":"mode","display":"工作模式","type":"select","options":{"a":"自动识别语言"}},
              {"key":"deck","display":"默认牌组","type":"dynamic-select","default":"日常词汇"},
              {"key":"prompt","display":"较长的配置项标题需要换行显示","default":"Translate this sentence into Simplified Chinese. 保留原文中的数字、标点和英文缩写。"},
              {"key":"option","display":"其他选项","default":"默认值"}]}
            """);
        var page = new PluginServicesPage(new PluginCatalog(), () => new Settings());
        var dialog = page.CreatePluginDialog(new PluginInstance { Name = "示例服务", Directory = folder.Name, Kind = "collection" });
        var layout = (Grid)((Border)dialog.Content).Child;
        var viewport = (ScrollViewer)layout.Children[1];
        Render(dialog, "plugin", 620, 600);
        if (viewport.ScrollableHeight <= 0)
            throw new InvalidOperationException("Long plugin forms must scroll");
        foreach (Border card in ((StackPanel)viewport.Content).Children)
        foreach (UIElement child in ((StackPanel)card.Child).Children)
        {
            if (child is not Grid row) continue;
            var input = (Control)row.Children[1];
            if (input is ComboBox picker)
            {
                if (!Equals(picker.SelectedValue, "a"))
                    throw new InvalidOperationException("Plugin selection must retain the configured key");
                var grid = (Grid)VisualTreeHelper.GetChild(picker, 0);
                var presenter = grid.Children.OfType<ContentPresenter>().Single();
                if (VisualTreeHelper.GetChild(presenter, 0) is not TextBlock { Text: "自动识别语言" })
                    throw new InvalidOperationException("Plugin option must show its label without the internal key");
            }
            if (input is TextBox text && text.Text.StartsWith("Translate ", StringComparison.Ordinal) &&
                (text.LineCount < 2 || text.ExtentHeight > text.ViewportHeight + 1))
                throw new InvalidOperationException("Wrapped plugin text is clipped");
            double available = input.ActualHeight - input.Padding.Top - input.Padding.Bottom
                - input.BorderThickness.Top - input.BorderThickness.Bottom;
            if (available < input.FontFamily.LineSpacing * input.FontSize)
                throw new InvalidOperationException($"Clipped plugin field: {((TextBlock)row.Children[0]).Text}");
        }
    }

    private static void Render(Window window, string name, int width, int height)
    {
        // Exercise real templates without showing windows or starting OCR and global hotkeys.
        var content = (UIElement)window.Content;
        window.Content = null;
        var host = new Border { Child = content, Background = Palette.Canvas, FlowDirection = window.FlowDirection };
        TextBlock.SetForeground(host, Palette.Text);
        TextBlock.SetFontFamily(host, window.FontFamily);
        TextBlock.SetFontSize(host, window.FontSize);
        foreach (bool dark in new[] { false, true })
        {
            Palette.Update(dark, false);
            host.Measure(new Size(width, height));
            host.Arrange(new Rect(0, 0, width, height));
            host.UpdateLayout();
            var bitmap = new RenderTargetBitmap(width, height, 96, 96, PixelFormats.Pbgra32);
            bitmap.Render(host);
            if (Environment.GetEnvironmentVariable("VOFELO_THEME_PREVIEWS") is string directory)
            {
                Directory.CreateDirectory(directory);
                using var file = File.Create(Path.Combine(directory, $"{name}-{(dark ? "dark" : "light")}.png"));
                var encoder = new PngBitmapEncoder();
                encoder.Frames.Add(BitmapFrame.Create(bitmap));
                encoder.Save(file);
            }
        }
    }

    private static void Check(Brush brush, int rgb)
    {
        if (brush is not SolidColorBrush solid || solid.Color != Color.FromRgb((byte)(rgb >> 16), (byte)(rgb >> 8), (byte)rgb))
            throw new InvalidOperationException($"Expected #{rgb:X6}, got {brush}");
    }
}
