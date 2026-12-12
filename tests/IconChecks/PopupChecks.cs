using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using VOFELO;
using Forms = System.Windows.Forms;

internal static class PopupChecks
{
    private static IEnumerable<T> Descendants<T>(DependencyObject root)
    {
        if (root is T match) yield return match;
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
            foreach (var child in Descendants<T>(VisualTreeHelper.GetChild(root, i))) yield return child;
    }

    internal static void Run()
    {
        var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
        app.Resources.MergedDictionaries.Add(new ResourceDictionary {
            Source = new Uri("/VOFELO;component/Assets/FluentIcons.xaml", UriKind.Relative) });
        app.Resources.Add(typeof(Button), new Style(typeof(Button)));
        app.Resources.Add("DropdownMenuItem", new Style(typeof(MenuItem)));
        var screens = Forms.Screen.AllScreens;
        var image = BitmapSource.Create(160, 80, 96, 96, PixelFormats.Bgra32, null, new byte[160*80*4], 640);
        var editor = new EditorWindow(() => image);
        var popup = (Popup)typeof(EditorWindow).GetField("toolSettingsPopup", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(editor)!;
        void Flush() => app.Dispatcher.Invoke(() => {}, DispatcherPriority.ApplicationIdle);
        Window Host(UIElement content, Forms.Screen screen)
        {
            var host = new Window { Content = content, Width = 640, Height = 180, Opacity = 0, ShowInTaskbar = false };
            WindowLayout.CenterOn(host, screen);
            host.Show();
            return host;
        }
        void Focus(Window host)
        {
            host.Activate();
            Flush();
            if (!host.IsActive) throw new InvalidOperationException("Test host did not receive focus");
        }
        try
        {
            var bar = Host(editor.InlineBar, screens.First());
            var canvas = Host(editor.RecordingSurface, screens.First());
            var other = Host(new Grid(), screens.Last());
            var shape = Descendants<Button>(editor.InlineBar).First(b => Equals(b.ToolTip, "形状"));
            void Open()
            {
                Focus(bar);
                shape.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Flush();
                if (!popup.IsOpen) throw new InvalidOperationException("Properties did not open");
            }
            Open();
            Focus(canvas);
            if (!popup.IsOpen) throw new InvalidOperationException("Properties closed while drawing");
            Focus(other);
            if (popup.IsOpen || !bar.IsVisible || !canvas.IsVisible || !editor.DrawingToolSelected)
                throw new InvalidOperationException("Switching windows must dismiss only the properties");
            Open();
            bar.Hide();
            Flush();
            if (popup.IsOpen) throw new InvalidOperationException("Hidden toolbar left its popup visible");
            bar.Show();
            Open();
            bar.WindowState = WindowState.Minimized;
            Flush();
            if (popup.IsOpen) throw new InvalidOperationException("Minimized toolbar left its popup visible");
            bar.WindowState = WindowState.Normal;
            Open();
            canvas.Close();
            Flush();
            if (popup.IsOpen) throw new InvalidOperationException("Closed canvas left its popup visible");
            Console.WriteLine("PASS drawing, cross-window dismissal, reopening, hiding and closing");

            EditorWindow.Pin(image);
            Flush();
            var pin = app.Windows.OfType<Window>().Single(w => w.Content is PinnedChrome);
            var picture = Descendants<Image>(pin).First(i => i.ContextMenu != null);
            var menu = picture.ContextMenu!;
            menu.PlacementTarget = picture;
            menu.IsOpen = true;
            Flush();
            var opacity = menu.Items.OfType<MenuItem>().Single(m => Equals(m.Header, "透明度"));
            opacity.RaiseEvent(new MouseEventArgs(Mouse.PrimaryDevice, 0) { RoutedEvent = Mouse.MouseEnterEvent });
            Flush();
            bool HasOpacityList() => PresentationSource.CurrentSources.OfType<PresentationSource>()
                .Where(s => s.RootVisual != null).SelectMany(s => Descendants<TextBlock>(s.RootVisual))
                .Any(text => text.Text == "25%" && text.IsVisible);
            if (!HasOpacityList()) throw new InvalidOperationException("Opacity menu did not open");
            Focus(other);
            if (menu.IsOpen || HasOpacityList() || !pin.IsVisible || !pin.Topmost)
                throw new InvalidOperationException("Opacity dismissal must preserve the pin");
            Console.WriteLine("PASS opacity menu closes while pinned image stays visible");
        }
        finally
        {
            foreach (var window in app.Windows.OfType<Window>().ToArray()) window.Close();
        }
    }
}
