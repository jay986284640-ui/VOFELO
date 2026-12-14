using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.IO;
using System.Linq;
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
        var compact = TranslationPlacement.AutoSize(secondaryArea, 1200);
        if (compact != new Size(410, 470) ||
            TranslationPlacement.AutoSize(secondaryArea, 320) != new Size(410, 400) ||
            TranslationPlacement.AutoSize(primaryArea, 1200) != new Size(410, 790) ||
            TranslationPlacement.AutoSize(primaryArea, 545) != new Size(410, 545))
            throw new InvalidOperationException("Translation content sizing failed");
        foreach (int left in new[] { -3840, 1920 })
        {
            var area = new System.Drawing.Rectangle(left, -160, 3840, 2016);
            var selection = new System.Drawing.Rectangle(area.Right - 100, area.Bottom - 30, 80, 20);
            var bounds = TranslationPlacement.Place(area, selection, 1230, 1410, 3);
            if (!area.Contains(bounds) || bounds.IntersectsWith(selection))
                throw new InvalidOperationException("Translation placement escaped the destination or covered the selection");
        }
        CheckTranslationResize();
        var main = new MainWindow();
        Render(main.CreateSettingsWindow(), "settings", 864, 580);
        CheckAppearance();
        CheckShortcutReset();
        CheckPluginDialog();
        Render(new TranslationWindow(new PluginCatalog(), () => new Settings(), new SpeechPlayback()), "translation", (int)compact.Width, (int)compact.Height);
        Render(new OcrWindow(() => new Settings(), new PluginCatalog(), _ => { }), "ocr", 630, 310);
        Console.WriteLine("Theme and DPI checks passed");
    }

    private static void CheckTranslationResize()
    {
        var area = new System.Drawing.Rectangle(0, 0, 1920, 1040);
        var selection = new System.Drawing.Rectangle(760, 500, 320, 30);
        var initial = TranslationPlacement.Place(area, selection, 410, 400, 1);
        var bounds = initial;
        foreach (int height in new[] { 490, 510, 650, 400, 650 })
        {
            bounds = TranslationPlacement.ResizeInPlace(area, bounds, selection, height, 1);
            if (bounds.Location != initial.Location || bounds.Height != Math.Min(height, 502))
                throw new InvalidOperationException("Translation jumped or exceeded the available space after a result update");
        }
        selection.Y = 750;
        var above = TranslationPlacement.Place(area, selection, 410, 400, 1);
        if (above.Bottom > selection.Top ||
            TranslationPlacement.ResizeInPlace(area, above, selection, 650, 1) != above ||
            TranslationPlacement.ResizeInPlace(area, above, null, 650, 1).Height != 650)
            throw new InvalidOperationException("Translation must protect the selection until the window is dragged");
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
        var picker = appearance.Children.OfType<DockPanel>().Single().Children.OfType<ComboBox>().Single();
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
    }

    private static void CheckShortcutReset()
    {
        var settings = new Settings { DelayedCaptureSeconds = 10 };
        settings.ShortcutEnabled["选中文字翻译"] = false;
        settings.ShortcutEnabled["截图 OCR"] = false;
        var window = new MainWindow(settings).CreateSettingsWindow();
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
        var host = new Border { Child = content, Background = Palette.Canvas };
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
