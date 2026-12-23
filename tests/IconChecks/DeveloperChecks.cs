
using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using VOFELO;

internal static class DeveloperChecks
{
    internal static void Run()
    {
        NetworkChecks.Run().GetAwaiter().GetResult();
        CheckSelectionTiming().GetAwaiter().GetResult();
        CheckSpeechOwnership().GetAwaiter().GetResult();
        CheckToolbarFit();
        var area=new Rect(1920,120,1600,900);
        Equal(new Rect(2320,370,800,400),SelectionGeometry.HistoryPreview(area,new Size(800,400)),"Center history on one offset monitor");
        Equal(new Rect(1920,170,1600,800),SelectionGeometry.HistoryPreview(area,new Size(4000,2000)),"Fit wide history without distortion");
        Equal(new Rect(1920,620,800,400),SelectionGeometry.HistoryPreview(area,new Size(800,400),new Point(1500,950)),"Keep history drag inside monitor");
        var portrait = new Rect(-1080,-320,1080,1920);
        Equal(new Rect(-780,-320,480,1920), SelectionGeometry.HistoryPreview(portrait,new Size(960,3840)),
            "Tall history stays centered on a portrait display left of primary");
        Equal(new Rect(-480,-320,480,960), SelectionGeometry.HistoryPreview(portrait,new Size(480,960),new Point(100,-500)),
            "Dragging history toward primary clamps both edges");
        CheckRecordingLimits();
        CheckPlugins();
    }

    private static async Task CheckSelectionTiming()
    {
        foreach (int[] releases in new[] { new[] { 25, 100 }, new[] { 100, 25 } })
        {
            int time = 0;
            await TranslationSelection.WaitForShortcutRelease(
                () => time < releases[0] || time < releases[1], () => true,
                delay => { time += delay; return Task.CompletedTask; }, () => time);
            Equal(100, time, "fallback waits for the modifier and shortcut letter");
        }

        int elapsed = 0;
        Task Advance(int delay) { elapsed += delay; return Task.CompletedTask; }
        await TranslationSelection.WaitForShortcutRelease(() => true, () => elapsed < 50, Advance, () => elapsed);
        Equal(50, elapsed, "fallback returns when foreground changes");
        elapsed = 0;
        await TranslationSelection.WaitForShortcutRelease(() => true, () => true, Advance, () => elapsed);
        Equal(2500, elapsed, "fallback key wait has a deadline");

        int retries=0;
        int reads=0;
        var bounds=new System.Drawing.Rectangle(20,30,40,50);
        async Task<string> Read(Func<bool> focused,Func<bool> clipboardChanged,int readyAt=0)
        {
            elapsed=0;
            retries=0;
            reads=0;
            var result=await TranslationSelection.ReadCopyResultAsync(
                () => ("",bounds), focused, () => true, clipboardChanged,
                () => { reads++; return elapsed>=readyAt ? "selected Anki text" : ""; }, () => retries++, bounds, Advance, () => elapsed);
            Equal(bounds,result.Bounds,"selection keeps its anchor");
            return result.Text;
        }
        Equal("selected Anki text",await Read(() => true,() => elapsed>=350),"delayed clipboard response is read");
        Equal(0,retries,"no fallback when Ctrl+C succeeds");
        Equal("selected Anki text",await Read(() => true,() => retries>0),"Ctrl+Insert fallback supplies the selected text");
        Equal(1,retries,"Ctrl+Insert is tried only once");
        Equal("",await Read(() => true,() => false),"stale clipboard content is ignored");
        Equal(0,reads,"clipboard contents are not read without a new update");
        Equal(600,elapsed,"manual input stops waiting after a silent copy retry");
        Equal(1,retries,"manual input still tries Ctrl+Insert once");
        Equal("selected Anki text",await Read(() => true,() => elapsed>=100,900),"delayed rendering can finish beyond the idle deadline");
        Equal("",await Read(() => elapsed<50,() => elapsed>=350),"focus change discards the pending copy");
        Equal(0,retries,"no fallback is sent to a different window");
    }

    private static void CheckRecordingLimits()
    {
        var bounds = new System.Drawing.Rectangle(0, 0, 64, 64);
        Equal(TimeSpan.FromSeconds(60), new RegionRecorder(bounds, "test.gif", true, 60, false).Limit, "GIF duration cap");
        Equal(TimeSpan.FromMinutes(5), new RegionRecorder(bounds, "test.mp4", false, 30, false).Limit, "MP4 duration cap");
        try
        {
            _ = new RegionRecorder(bounds, "test.gif", true, 61, false);
            throw new InvalidOperationException("Recording accepted 61 FPS");
        }
        catch (ArgumentOutOfRangeException) { Console.WriteLine("PASS recorder rejects 61 FPS"); }
    }

    private static void CheckToolbarFit()
    {
        var toolbar=new StackPanel();
        var buttons=new WrapPanel();
        buttons.Children.Add(new Button {Width=40,Height=32,Margin=new Thickness(2)});
        buttons.Children.Add(new Button {Width=36,Height=32,Visibility=Visibility.Collapsed});
        toolbar.Children.Add(buttons);
        var frame=PinnedChrome.CreateEditorToolbar(toolbar,800);
        var unconstrained=new Size(double.PositiveInfinity,double.PositiveInfinity);
        frame.Measure(unconstrained);
        Equal(46d,frame.DesiredSize.Width,"a wide screen leaves only the visible button, its margin, and the toolbar border");

        var narrow=PinnedChrome.CreateEditorToolbar(new Border {Width=600,Height=32},320);
        narrow.Measure(unconstrained);
        Equal(312d,narrow.DesiredSize.Width,"a toolbar that cannot fit is constrained to the available width");
    }

    private static async Task CheckSpeechOwnership()
    {
        var playback=new SpeechPlayback();
        var first=playback.RunAsync(token=>Task.Delay(System.Threading.Timeout.InfiniteTimeSpan,token));
        var second=playback.RunAsync(token=>Task.Delay(System.Threading.Timeout.InfiniteTimeSpan,token));
        await ExpectCanceled(first,"starting another read cancels the previous speech");
        Equal(false,second.IsCompleted,"the previous speech cannot clear or stop the current read");
        playback.Stop();
        await ExpectCanceled(second,"explicit stop cancels the current read");
        await playback.RunAsync(_=>Task.CompletedTask);
        playback.Stop();

        static async Task ExpectCanceled(Task speech,string step)
        {
            try { await speech.WaitAsync(TimeSpan.FromSeconds(2)); }
            catch(OperationCanceledException) { Console.WriteLine("PASS "+step);return; }
            throw new InvalidOperationException(step);
        }
    }

    private static void CheckPlugins()
    {
        string original = Storage.Root;
        string originalBundle = Storage.BundleRoot;
        var root = Directory.CreateTempSubdirectory("vofelo-regression-");
        Storage.BundleRoot = Storage.Root = root.FullName;
        try
        {
            var cache = root.CreateSubdirectory("cache").FullName;
            var catalog = new PluginCatalog();
            foreach(var (kind, script, expected) in new[]
            {
                ("recognize", "function recognize(image, lang, options) { return options.config.prefix + lang; }", "test-en"),
                ("translate", "function translate(text, from, to) { const url = new URL('https://example.test/?q=' + encodeURIComponent(text)); return url.search.slice(3) + ':' + to; }", "text:zh"),
                ("tts", "async function tts() { return [82,73,70,70]; }", "UklGRg==")
            })
            {
                var file = WritePackage(root.FullName, kind, script);
                var package = PotPackage.Install(file);
                var item = catalog.Add(package);
                var fallback = new PluginCatalog();
                fallback.Services.Add(new PluginInstance { Kind = kind, Directory = "missing" });
                fallback.Services.Add(new PluginInstance { Kind = kind, Directory = item.Directory, Enabled = false });
                fallback.Services.Add(item);
                Equal(item, fallback.Available(kind).Single().Service, kind + " skips missing and disabled services");
                catalog.Save();
                Equal(item.Key, PluginCatalog.Load().Services.Single(entry => entry.Kind == kind).Key, kind + " installation persists");
                var call = new PluginCall(package.DirectoryPath, cache, kind, kind=="recognize" ? "AA==" : "text",
                    "en", "zh", new(){["prefix"]="test-"}, "Direct", "");
                Equal(expected, PotRuntime.Execute(call), kind + " runtime result");
                Equal(package.DirectoryPath, PotPackage.Install(file).DirectoryPath, "same package is installed once");
            }
            var translator = catalog.Services.Single(item => item.Kind=="translate");
            translator.Name = "custom name";
            translator.Enabled = false;
            translator.LocalOnly = true;
            translator.ProtectedConfig = WindowsSecrets.Protect("{\"example\":\"user configuration\"}");
            catalog.Save();
            Storage.Root = root.CreateSubdirectory("user").FullName;
            catalog = PluginCatalog.Load();
            Storage.BundleRoot = root.CreateSubdirectory("new-build").FullName;
            catalog = PluginCatalog.Load();
            var migrated = catalog.Services.Single(item => item.Key == translator.Key);
            Equal(translator.ProtectedConfig, migrated.ProtectedConfig, "old plugin configuration survives relocation");
            Equal(true, migrated.Package().DirectoryPath.StartsWith(Storage.Root), "installed plugin migrated to user profile");
            string previous = migrated.Package().DirectoryPath;
            var upgradeRoot = root.CreateSubdirectory("upgrade").FullName;
            var upgrade = catalog.Install(WritePackage(upgradeRoot,"translate","function translate() { return 'updated'; }"));
            var upgraded = PluginCatalog.Load().Services.Single(item => item.Kind=="translate");
            Equal(translator.Key, upgraded.Key, "upgrading retains the same plugin instance");
            Equal("custom name", upgraded.Name, "upgrading retains the display name");
            Equal(false, upgraded.Enabled, "upgrading retains the disabled state");
            Equal(true, upgraded.LocalOnly, "upgrading retains the network permission");
            Equal(translator.ProtectedConfig, upgraded.ProtectedConfig, "upgrading retains user configuration");
            Equal(upgrade.DirectoryPath, upgraded.Package().DirectoryPath, "upgrading persists the new plugin files");
            Equal(false, Directory.Exists(previous), "upgrading prunes the previous version");

            using var listener = new TcpListener(IPAddress.Loopback, 0);
            listener.Start();
            int port = ((IPEndPoint)listener.LocalEndpoint).Port;
            var collection = PotPackage.Install(WritePackage(root.FullName, "collection", """
                async function collection(text, target, {utils}) {
                    const result = await utils.http.fetch(text, {
                        method: "POST", body: utils.http.Body.json({action:"addNote", params:{note:target}})
                    });
                    if (result.data.error) throw Error(result.data.error);
                    return true;
                }
                """));
            var callCollection = new PluginCall(collection.DirectoryPath, cache, "collection", $"http://127.0.0.1:{port}/",
                "en", "zh", new(), "Custom", "http://127.0.0.1:1",
                CollectionTarget: JsonSerializer.SerializeToElement(new { deckName="friends" }));
            var response = ServeAnki(listener, "{\"result\":123,\"error\":null}");
            Equal("confirmed", PotRuntime.Execute(callCollection), "Anki plugin confirms a successful addNote");
            Equal(true, response.GetAwaiter().GetResult(), "Anki request sends the deck and bypasses the proxy for loopback");
            var rejectedResponse = ServeAnki(listener, "{\"result\":null,\"error\":\"duplicate note\"}");
            var failed = false;
            try { _ = PotRuntime.Execute(callCollection); }
            catch(Exception ex) when(ex.Message.Contains("duplicate note")) { failed = true; }
            Equal(true, rejectedResponse.GetAwaiter().GetResult(), "Anki error response came from the simulated service");
            Equal(true, failed, "Anki plugin propagates the service error");
            bool denied = false;
            try { _ = PotRuntime.Execute(callCollection with { LocalOnly=true }); }
            catch (Exception ex) when (ex.Message.Contains("禁止") || ex.Message.Contains("禁用")) { denied = true; }
            Equal(true, denied, "LocalOnly blocks plugin network access");
        }
        finally
        {
            Storage.Root = original;
            Storage.BundleRoot = originalBundle;
            root.Delete(true);
        }
    }

    private static async Task<bool> ServeAnki(TcpListener listener,string response)
    {
        using var timeout = new System.Threading.CancellationTokenSource(TimeSpan.FromSeconds(10));
        using var connection = await listener.AcceptTcpClientAsync(timeout.Token);
        using var stream = connection.GetStream();
        using var reader = new StreamReader(stream, Encoding.UTF8, leaveOpen: true);
        string? request = await reader.ReadLineAsync(timeout.Token);
        int length = 0;
        while (await reader.ReadLineAsync(timeout.Token) is { Length: >0 } header)
            if (header.StartsWith("Content-Length:", StringComparison.OrdinalIgnoreCase))
                length = int.Parse(header.AsSpan(15), System.Globalization.CultureInfo.InvariantCulture);
        var body = new char[length];
        if (await reader.ReadBlockAsync(body.AsMemory(), timeout.Token) != length)
            throw new EndOfStreamException("Incomplete Anki request body.");
        using var json = JsonDocument.Parse(new string(body));
        var data = json.RootElement;
        byte[] payload = Encoding.ASCII.GetBytes(response);
        byte[] headers = Encoding.ASCII.GetBytes($"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {payload.Length}\r\nConnection: close\r\n\r\n");
        await stream.WriteAsync(headers, timeout.Token);
        await stream.WriteAsync(payload, timeout.Token);
        return request == "POST / HTTP/1.1" && data.GetProperty("action").GetString() == "addNote" &&
            data.GetProperty("params").GetProperty("note").GetProperty("deckName").GetString() == "friends";
    }

    internal static string WritePackage(string root, string kind, string script)
    {
        string path = Path.Combine(root, kind + ".potext");
        using var zip = ZipFile.Open(path, ZipArchiveMode.Create);
        void Write(string name, string text)
        {
            using var writer = new StreamWriter(zip.CreateEntry(name).Open());
            writer.Write(text);
        }
        Write("info.json", JsonSerializer.Serialize(new {id="plugin.test."+kind, plugin_type=kind, display="Test "+kind, language=new {en="en"}}));
        Write("main.js", script);
        return path;
    }

    internal static void Equal<T>(T expected, T actual, string step)
    {
        if (!Equals(expected, actual))
            throw new InvalidOperationException($"{step}. Expected: {expected}. Actual: {actual}.");
        Console.WriteLine("PASS " + step);
    }
}
