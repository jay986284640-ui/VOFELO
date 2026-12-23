using System;
using System.IO;
using System.Linq;
using VOFELO;
var directory=Path.Combine(Path.GetTempPath(),"vofelo-storage-check-"+Guid.NewGuid());
Directory.CreateDirectory(directory); Storage.BundleRoot=Storage.Root=directory;
try
{
    void Check(bool condition,string label) { if(!condition)throw new Exception(label); Console.WriteLine("PASS "+label); }
    var legacyJson="""{"BaseUrl":"https://legacy.invalid","OcrUrl":"https://legacy.invalid/ocr","ProxyMode":"Direct","HistoryEnabled":false}""";
    File.WriteAllText(Path.Combine(directory,"settings.json"),legacyJson);
    Check(Storage.Load().ProxyMode=="Direct","read user settings and ignore retired service settings");
    Check(Storage.Load().ThemeMode=="System","profiles without a theme follow Windows");
    Check(Storage.Load().UiLanguage=="zh-CN" && new Settings {UiLanguage="unknown"}.UiLanguage=="zh-CN","default UI language");
    foreach (var code in new[] {"zh-CN","zh-TW","en","ja","ko","fr","es","ar","ru"})
    {
        Storage.Save(new Settings { UiLanguage=code });
        UiText.Language=Storage.Load().UiLanguage;
        Check(UiText.Language==code && (code=="zh-CN" || UiText.Get("软件语言")!="软件语言")
            && UiText.Format("{0} 秒后截图",5).Contains('5')
            && Storage.Load().ShortcutEnabled.ContainsKey("延时截图"),"language round trip "+code);
    }
    UiText.Language="zh-CN";
    File.WriteAllText(Path.Combine(directory,"settings.json"), """{"ThemeMode":"unknown","ProxyMode":"Direct"}""");
    Check(Storage.Load().ThemeMode=="System","unrecognized theme falls back to Windows");
    File.WriteAllText(Path.Combine(directory,"settings.json"),legacyJson);
    Storage.Root=Path.Combine(directory,"profile");
    Check(Storage.Load().ProxyMode=="Direct" && File.Exists(Path.Combine(Storage.Root,"settings.json")),"migrate old portable settings");
    Storage.BundleRoot=Directory.CreateDirectory(Path.Combine(directory,"next-build")).FullName;
    var bundleDefaults=Path.Combine(Storage.BundleRoot,"settings.defaults.json");
    File.WriteAllText(bundleDefaults,"""{"TranslateHotkey":"Alt+T"}""");
    Check(Storage.Load().ProxyMode=="Direct" && !Storage.Load().HistoryEnabled,"migration survives moving the executable");
    Storage.Root=Path.Combine(directory,"fresh-profile");
    Check(Storage.Load().TranslateHotkey=="Alt+T" && !Directory.Exists(Storage.Root),"read defaults without saving a user copy");
    Storage.Save(new Settings { TranslateHotkey="Alt+D" });
    File.WriteAllText(bundleDefaults,"""{"TranslateHotkey":"Alt+F"}""");
    File.WriteAllText(Path.Combine(Storage.BundleRoot,"settings.json"),legacyJson);
    Check(Storage.Load().TranslateHotkey=="Alt+D","saved user shortcuts win over updated defaults and stale portable settings");
    Storage.BundleRoot=directory;
    Check(Storage.Load().TranslateHotkey=="Alt+D","user settings follow the Windows account across builds");
    var defaults=new Settings();
    Check(defaults.DelayedCaptureSeconds==3 && new Settings {DelayedCaptureSeconds=37}.DelayedCaptureSeconds==3,"delay defaults to three seconds");
    Storage.Save(new Settings {DelayedCaptureSeconds=10});
    Check(Storage.Load().DelayedCaptureSeconds==10,"capture delay persists");
    var defaultKeys=new[] {defaults.CaptureHotkey,defaults.TranslateHotkey,defaults.OcrHotkey}.Concat(defaults.ExtraHotkeys.Values).ToList();
    Check(defaultKeys.SequenceEqual(new[]{"Ctrl+D1","Ctrl+D2","Ctrl+D3","Ctrl+D4"}),"default shortcuts are Ctrl+1 through Ctrl+4");
    Check(defaults.ShortcutEnabled.Count==4 && defaults.ShortcutEnabled.Values.All(enabled=>enabled),"all four default shortcuts are enabled");
    Check(!defaults.ExtraHotkeys.ContainsKey("长截图") && !defaults.ShortcutEnabled.ContainsKey("长截图"),"long capture is a local capture action");
    Check(!defaults.ExtraHotkeys.ContainsKey("窗口截图") && !defaults.ShortcutEnabled.ContainsKey("窗口截图"),"window selection has no dedicated global shortcut");
    Storage.Save(new Settings {CaptureHotkey="Ctrl+Alt+K",ExtraHotkeys=new() { ["剪贴板翻译"]="Ctrl+Alt+B", ["GIF 录制"]="Ctrl+Alt+G" },ShortcutEnabled=new() { ["区域截图"]=false, ["剪贴板翻译"]=true, ["GIF 录制"]=true }});
    var customKeys=Storage.Load();Check(customKeys.CaptureHotkey=="Ctrl+Alt+K" && customKeys.ExtraHotkeys.Count==0 && customKeys.ShortcutEnabled.Count==1 && !customKeys.ShortcutEnabled["区域截图"],"retired shortcuts removed while custom keys and disabled state are preserved");
    Storage.Save(new Settings { ProxyMode="Direct" }); Check(Storage.Load().ProxyMode=="Direct","settings roundtrip");
    Storage.Save(new Settings { ProxyMode="Custom",ProxyUrl="socks5://127.0.0.1:1080" });
    var proxySettings=Storage.Load(); Check(proxySettings.ProxyMode=="Custom" && proxySettings.ProxyUrl=="socks5://127.0.0.1:1080","proxy settings roundtrip");
    var shortcutSettings=new Settings(); shortcutSettings.ExtraHotkeys["延时截图"]="Ctrl+Shift+G"; Storage.Save(shortcutSettings); Check(Storage.Load().ExtraHotkeys["延时截图"]=="Ctrl+Shift+G","additional shortcuts roundtrip");

    foreach(var mode in new[]{"Direct","System","Custom"})
        Services.ValidateProxy(new Settings {ProxyMode=mode,ProxyUrl="socks5://127.0.0.1:1080"});
    foreach(var address in new[]{"https://localhost:0","http://guest@localhost:80","http://localhost/path"})
    {
        bool rejected=false;
        try { Services.ValidateProxy(new Settings {ProxyMode="Custom",ProxyUrl=address}); }
        catch(InvalidOperationException) { rejected=true; }
        Check(rejected,"invalid proxy address: "+address);
    }
}
finally { Directory.Delete(directory,true); }
