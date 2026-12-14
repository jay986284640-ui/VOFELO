
using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Threading;
using VOFELO;
using Forms = System.Windows.Forms;

internal static class CandidateChecks
{
    private const string Sample = "VOFELO regression sample";
    private const string OcrResult = "VOFELO OCR fixture";
    private const string TranslationPrefix = "Translated: ";

    [DllImport("user32.dll")] private static extern nint GetForegroundWindow();
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern nint FindWindow(string? className, string title);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(nint window, out uint processId);
    private static bool HasMainWindow(Process process)
    {
        if (process.HasExited) throw new InvalidOperationException($"Candidate exited with code {process.ExitCode}.");
        var handle = FindWindow(null, UiText.Get("VOFELO · 翻译与 OCR"));
        return handle != 0 && GetWindowThreadProcessId(handle, out uint owner) != 0 && owner == process.Id;
    }
    [DllImport("user32.dll")] private static extern bool GetGUIThreadInfo(uint threadId, ref GuiThreadInfo info);
    [StructLayout(LayoutKind.Sequential)]
    private struct GuiThreadInfo
    {
        public int Size, Flags;
        public nint Active, Focus, Capture, MenuOwner, MoveSize, Caret;
        public int Left, Top, Right, Bottom;
    }

    private static bool OverlayCapturedMouse(int processId)
    {
        var info = new GuiThreadInfo { Size = Marshal.SizeOf<GuiThreadInfo>() };
        return GetGUIThreadInfo(0, ref info) && info.Capture != 0 && IsForeground(processId);
    }
    [DllImport("user32.dll")] private static extern void keybd_event(byte key, byte scan, uint flags, nuint extra);
    [DllImport("user32.dll")] private static extern void mouse_event(uint flags, uint dx, uint dy, uint data, nuint extra);

    internal static void Run(string directory, string edition)
    {
        CheckBundle(directory,edition);
        bool lite = edition == "lite";
        if (!lite) InstallFixtures();

        var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
        var text = new TextBox {Text=Sample, FontSize=24, Margin=new Thickness(20)};
        var sampleWindow = new Window { Title="VOFELO test source", Width=540, Height=280,
            WindowStartupLocation=WindowStartupLocation.CenterScreen, Content=text };
        using var candidate = Process.Start(new ProcessStartInfo(Path.Combine(Storage.Root,"VOFELO.exe"))
            { UseShellExecute=false, WorkingDirectory=Storage.Root })
            ?? throw new InvalidOperationException("Failed to start the packaged application.");
        var cursor = Forms.Cursor.Position;
        try
        {
            string? configFile = Environment.GetEnvironmentVariable("VOFELO_TEST_STEP_LOG");
            void Step(string label)
            {
                string line = $"{DateTime.UtcNow:O} {label} foreground=0x{GetForegroundWindow():X}";
                Console.WriteLine(line);
                if (!string.IsNullOrEmpty(configFile))
                    File.AppendAllText(configFile, line + Environment.NewLine);
            }

            sampleWindow.Show();
            var sourceHandle = new System.Windows.Interop.WindowInteropHelper(sampleWindow).Handle;
            void FocusSource()
            {
                sampleWindow.Activate();
                text.Focus();
                Wait(() => GetForegroundWindow() == sourceHandle, "test source receives foreground focus");
            }

            void DragSelection()
            {
                var from = sampleWindow.PointToScreen(new Point(50, 95));
                var to = sampleWindow.PointToScreen(new Point(350, 195));
                Forms.Cursor.Position = new((int)from.X, (int)from.Y);
                Pump(80);
                mouse_event(2, 0, 0, 0, 0);
                // The overlay reads the live cursor position when it handles mouse-down.
                Wait(() => OverlayCapturedMouse(candidate.Id), "overlay captured the drag origin");
                for(int step=1;step<=5;step++)
                {
                    Forms.Cursor.Position = new((int)(from.X+(to.X-from.X)*step/5), (int)(from.Y+(to.Y-from.Y)*step/5));
                    Pump(30);
                }
                mouse_event(4, 0, 0, 0, 0);
            }

            Step("Start candidate and confirm it remains running");
            // A tray application can go idle before the window that registers shortcuts exists.
            Wait(() => HasMainWindow(candidate), "candidate created its hotkey window");
            if (!candidate.WaitForInputIdle(15000)) throw new TimeoutException("Candidate UI did not become idle.");
            if(candidate.HasExited) throw new InvalidOperationException($"Candidate exited with code {candidate.ExitCode}.");
            FocusSource();
            if (lite)
            {
                Step("Check Lite leaves translation and OCR shortcuts available");
                foreach (byte key in new byte[] { 0x32, 0x33 })
                {
                    Shortcut(key);
                    Pump(2500);
                    if (GetForegroundWindow() != sourceHandle)
                        throw new InvalidOperationException("Lite activated a plugin shortcut");
                }
            }
            else
            {
                Step("Select the source text with Ctrl+A, then press Ctrl+2");
                Shortcut(0x41);
                Wait(() => text.SelectedText == Sample, "source selection is ready");
                Shortcut(0x32);
                Wait(() => HasValue(candidate.Id, Sample), "translation input contains the selected text");
                Wait(() => HasValue(candidate.Id, TranslationPrefix + Sample), "translation plugin result is rendered");
                Click(candidate.Id, "关闭");
            }

            FocusSource();
            Step("Press Ctrl+1, drag a region, and click Copy");
            Clipboard.Clear();
            Shortcut(0x31);
            Wait(() => IsForeground(candidate.Id), "the screenshot overlay receives keyboard focus");
            DragSelection();
            Click(candidate.Id, "复制");
            Wait(() => Clipboard.ContainsImage(), "the clipboard receives a captured image");
            var image = Clipboard.GetImage() ?? throw new InvalidOperationException("Clipboard image is missing.");
            var topLeft = sampleWindow.PointToScreen(new Point(50, 95));
            var bottomRight = sampleWindow.PointToScreen(new Point(350, 195));
            if (Math.Abs(image.PixelWidth - (bottomRight.X-topLeft.X)) > 3 || Math.Abs(image.PixelHeight - (bottomRight.Y-topLeft.Y)) > 3)
                throw new InvalidOperationException($"Copied image is {image.PixelWidth}x{image.PixelHeight}; expected drag dimensions {bottomRight.X-topLeft.X}x{bottomRight.Y-topLeft.Y}.");
            Wait(() => !Find(candidate.Id,"复制").Any(), "copy dismisses the screenshot overlay");
            if (lite)
            {
                Step("PASS Lite capture without bundled plugins");
                return;
            }

            FocusSource();
            Step("Press Ctrl+3 and drag a region to open OCR");
            Shortcut(0x33);
            Wait(() => IsForeground(candidate.Id), "the OCR overlay receives keyboard focus");
            DragSelection();
            Wait(() => HasValue(candidate.Id, OcrResult), "OCR plugin result is rendered");
            Click(candidate.Id,"翻译");
            Wait(() => HasValue(candidate.Id, TranslationPrefix + OcrResult), "OCR result is sent to the translation window");
            Step("PASS packaged application keyboard, mouse, translation, capture, and OCR");
        }
        catch
        {
            SaveDesktopScreenshot();
            throw;
        }
        finally
        {
            mouse_event(4, 0, 0, 0, 0);
            Forms.Cursor.Position = cursor;
            sampleWindow.Close();
            if(!candidate.HasExited) { candidate.Kill(true); candidate.WaitForExit(5000); }
            app.Shutdown();
        }
    }

    internal static void CheckBundle(string directory,string edition)
    {
        Storage.Root = Path.GetFullPath(directory);
        if (edition == "lite")
        {
            if (Directory.Exists(Path.Combine(directory,"plugins")) ||
                Directory.EnumerateFiles(directory,"*.potext",SearchOption.AllDirectories).Any() ||
                File.Exists(Path.Combine(directory,"plugin-services.json")))
                throw new InvalidOperationException("Lite must not ship plugins or plugin configuration");
            var shortcuts = Storage.Load().ShortcutEnabled;
            DeveloperChecks.Equal(true, shortcuts["区域截图"], "Lite enables region capture");
            DeveloperChecks.Equal(true, shortcuts["延时截图"], "Lite enables delayed capture");
            DeveloperChecks.Equal(false, shortcuts["选中文字翻译"], "Lite disables the translation shortcut");
            DeveloperChecks.Equal(false, shortcuts["截图 OCR"], "Lite disables the OCR shortcut");
            return;
        }
        var catalog = PluginCatalog.Load();
        DeveloperChecks.Equal(0, catalog.LoadErrors.Count, "bundled plugin manifests load successfully");
        foreach (var service in catalog.Services)
            if (service.CheckPackage(out var error) == null)
                throw new InvalidOperationException($"{service.Name}: {error}");
        Console.WriteLine("PASS bundled plugin integrity checks");
        var ids = catalog.Services.Select(service => service.Package().Id).ToArray();
        string translation = edition switch
        {
            "standard" => "plugin.pot-google-translate",
            "offline" => PotPackage.EcdictId,
            _ => throw new ArgumentException("Expected standard, offline or lite.", nameof(edition))
        };
        string[] expected = [translation,"plugin.pot-deepseek-custom",PotPackage.AnkiCollectionId,
            "plugin.com.TechDecryptor.volcengine_tts",PotPackage.PaddleId];
        DeveloperChecks.Equal(string.Join(", ",expected), string.Join(", ",ids), "packaged plugin IDs and order");
        DeveloperChecks.Equal(true, catalog.Services.All(service => service.Enabled == (service.Package().Id != PotPackage.AnkiCollectionId)),
            "Anki defaults to disabled and other bundled plugins are enabled");
        if(edition != "offline") return;
        var dictionary = catalog.Services[0];
        DeveloperChecks.Equal(true, dictionary.LocalOnly, "ECDICT defaults to offline");
        var cache = Directory.CreateTempSubdirectory("vofelo-ecdict-");
        try
        {
            var call = new PluginCall(dictionary.Package().DirectoryPath,cache.FullName,"translate","hello",
                "en","zh",new(),"Custom","http://127.0.0.1:1",LocalOnly:true,JsonTranslation:true);
            if(string.IsNullOrWhiteSpace(VocabularyTranslation.Read(PotRuntime.Execute(call)).Meaning))
                throw new InvalidOperationException("ECDICT did not return an offline definition for hello.");
            Console.WriteLine("PASS packaged ECDICT dictionary lookup with network disabled");
        }
        finally { cache.Delete(true); }
    }

    private static void InstallFixtures()
    {
        var catalog = PluginCatalog.Load();
        foreach(var item in catalog.Services) item.Enabled = false;
        var fixture = Directory.CreateTempSubdirectory("vofelo-fixtures-");
        try
        {
            catalog.Add(PotPackage.Install(DeveloperChecks.WritePackage(fixture.FullName,"translate",
                "function translate(text) { return 'Translated: ' + text; }"))).LocalOnly = true;
            catalog.Add(PotPackage.Install(DeveloperChecks.WritePackage(fixture.FullName,"recognize",
                "function recognize() { return 'VOFELO OCR fixture'; }"))).LocalOnly = true;
            catalog.Save();
        }
        finally { fixture.Delete(true); }
    }

    private static void Shortcut(byte key)
    {
        keybd_event(0x11,0,0,0);
        keybd_event(key,0,0,0);
        keybd_event(key,0,2,0);
        keybd_event(0x11,0,2,0);
    }

    private static bool IsForeground(int processId)
    {
        var handle = GetForegroundWindow();
        return handle != 0 && AutomationElement.FromHandle(handle).Current.ProcessId == processId;
    }

    private static System.Collections.Generic.IEnumerable<AutomationElement> Find(int processId,string? name)
    {
        var roots = AutomationElement.RootElement.FindAll(TreeScope.Children,
            new PropertyCondition(AutomationElement.ProcessIdProperty,processId)).Cast<AutomationElement>();
        System.Windows.Automation.Condition condition = name is null
            ? new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Edit)
            : new OrCondition(new PropertyCondition(AutomationElement.NameProperty,name),
                new PropertyCondition(AutomationElement.HelpTextProperty,name));
        return roots.SelectMany(root => root.FindAll(TreeScope.Descendants,condition).Cast<AutomationElement>());
    }

    private static bool HasValue(int processId,string text) => Find(processId,null).Any(element =>
        element.TryGetCurrentPattern(ValuePattern.Pattern,out var pattern) && ((ValuePattern)pattern).Current.Value == text);

    private static void Click(int processId,string name)
    {
        AutomationElement? button = null;
        Wait(() => (button = Find(processId,name).FirstOrDefault(element =>
            element.Current.IsEnabled && !element.Current.IsOffscreen && element.Current.ControlType == ControlType.Button)) is not null,
            $"find visible button '{name}'");
        var bounds = button!.Current.BoundingRectangle;
        Forms.Cursor.Position = new((int)(bounds.Left+bounds.Width/2), (int)(bounds.Top+bounds.Height/2));
        mouse_event(2,0,0,0,0);
        mouse_event(4,0,0,0,0);
        Pump(100);
    }

    private static void Wait(Func<bool> predicate,string expected)
    {
        var watch = Stopwatch.StartNew();
        while(watch.Elapsed < TimeSpan.FromSeconds(15))
        {
            try { if(predicate()) { Console.WriteLine("PASS " + expected); return; } }
            catch(ElementNotAvailableException) { }
            catch(COMException) { }
            Pump(75);
        }
        throw new TimeoutException($"Timed out waiting for {expected}.");
    }

    private static void Pump(int milliseconds)
    {
        var frame = new DispatcherFrame();
        var timer = new DispatcherTimer { Interval=TimeSpan.FromMilliseconds(milliseconds) };
        timer.Tick += (_,_) => { timer.Stop(); frame.Continue=false; };
        timer.Start();
        Dispatcher.PushFrame(frame);
    }

    private static void SaveDesktopScreenshot()
    {
        string? path = Environment.GetEnvironmentVariable("VOFELO_TEST_SCREENSHOT");
        if(string.IsNullOrEmpty(path)) return;
        try
        {
            var bounds = Forms.Screen.FromPoint(Forms.Cursor.Position).Bounds;
            using var image = new System.Drawing.Bitmap(bounds.Width,bounds.Height);
            using var graphics = System.Drawing.Graphics.FromImage(image);
            graphics.CopyFromScreen(bounds.Location,System.Drawing.Point.Empty,bounds.Size);
            image.Save(path,System.Drawing.Imaging.ImageFormat.Png);
        }
        catch(Exception error) { Console.Error.WriteLine($"Could not save failure screenshot: {error.Message}"); }
    }
}
