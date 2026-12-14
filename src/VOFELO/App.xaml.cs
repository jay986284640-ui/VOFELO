using System;
using System.Threading;
using System.Windows;
using System.Windows.Threading;
using Forms = System.Windows.Forms;

namespace VOFELO;
public partial class App : Application
{
    static App() => ToolTipLifetime.Register();
    private Mutex? mutex;
    private Forms.NotifyIcon? tray;
    private System.Drawing.Icon? trayIcon;
    private EventWaitHandle? activate;
    private DispatcherTimer? activationTimer;
    protected override void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);
        if(Array.IndexOf(e.Args,"--plugin-worker")>=0)
        {
            UiText.Language = Environment.GetEnvironmentVariable("VOFELO_UI_LANGUAGE") ?? "zh-CN";
            Console.OutputEncoding=new System.Text.UTF8Encoding(false);
            Console.InputEncoding=System.Text.Encoding.UTF8;
            try
            {
                var call=System.Text.Json.JsonSerializer.Deserialize<PluginCall>(Console.In.ReadToEnd())!;
                Console.Write(PotRuntime.Execute(call));
                Shutdown(0);
            }
            catch(Exception ex) { Console.Write(ex.Message); Shutdown(1); }
            return;
        }
        EventManager.RegisterClassHandler(typeof(Window), FrameworkElement.LoadedEvent, new RoutedEventHandler((sender, _) => WindowTheme.Apply((Window)sender)));
        mutex = new Mutex(true, @"Local\VOFELO.Instance", out bool first);
        activate = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\VOFELO.Activate");
        if (!first) { activate.Set(); Shutdown(); return; }
        try
        {
            if(VOFELO.Startup.IsEnabled())VOFELO.Startup.SetEnabled(true);
            using var iconStream=GetResourceStream(new Uri("/VOFELO;component/Assets/AppIcon.ico",UriKind.Relative)).Stream;
            using var originalIcon=new System.Drawing.Icon(iconStream);trayIcon=(System.Drawing.Icon)originalIcon.Clone();
            var menu = new Forms.ContextMenuStrip();
            var settings = Storage.Load();
            UiText.Language = settings.UiLanguage;
            WindowTheme.Start(menu, settings.ThemeMode);
            var window = new MainWindow(settings); MainWindow = window;
            tray = new Forms.NotifyIcon { Text = "VOFELO", Icon = trayIcon, Visible = true };
            tray.DoubleClick += (_, _) => window.OpenSettings();
            menu.Items.Add("", null, (_, _) => window.OpenSettings()).Tag = "打开";
            menu.Items.Add("", null, (_, _) => window.OpenSettings()).Tag = "配置";
            menu.Items.Add("", null, (_, _) => window.Capture()).Tag = "截图";
            menu.Items.Add("", null, (_, _) => Shutdown()).Tag = "退出";
            tray.ContextMenuStrip = menu;
            RefreshTrayLanguage();
            activationTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(300) };
            activationTimer.Tick += (_, _) => { if (activate.WaitOne(0)) window.OpenSettings(); };
            activationTimer.Start(); new System.Windows.Interop.WindowInteropHelper(window).EnsureHandle();
        }
        catch (Exception ex) { MessageBox.Show(ex.Message, UiText.Get("启动失败")); Shutdown(1); }
    }
    internal void RefreshTrayLanguage()
    {
        if (tray?.ContextMenuStrip is not { } menu) return;
        menu.RightToLeft = UiText.Language == "ar" ? Forms.RightToLeft.Yes : Forms.RightToLeft.No;
        foreach (Forms.ToolStripItem item in menu.Items)
            if (item.Tag is string key) item.Text = UiText.Get(key);
    }

    protected override void OnExit(ExitEventArgs e)
    {
        WindowTheme.Stop();
        activationTimer?.Stop(); tray?.Dispose(); trayIcon?.Dispose(); activate?.Dispose(); mutex?.Dispose(); base.OnExit(e);
    }
}
